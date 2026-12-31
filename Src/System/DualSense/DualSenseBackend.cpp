#include "DualSenseBackend.h"
#include "DualSenseProtocol.h"

#include <hidsdi.h>
#include <hidpi.h>
#include <setupapi.h>

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

struct DualSenseBackend::Device
{
	HANDLE handle = INVALID_HANDLE_VALUE;
	HANDLE readEvent = nullptr;
	HANDLE writeEvent = nullptr;
	OVERLAPPED readOverlapped = {};
	OVERLAPPED writeOverlapped = {};
	bool readPending = false;
	bool writePending = false;

	std::string path;
	GamepadType type = GamepadType::DualSense;
	bool isBluetooth = false;
	uint8_t btSequence = 0;

	std::vector<uint8_t> readBuffer;
	std::vector<uint8_t> writeBuffer;

	GamepadReading lastReading = {};
	float lowVibration = 0.0f;
	float highVibration = 0.0f;
	GamepadTriggerEffect leftTriggerEffect = {};
	GamepadTriggerEffect rightTriggerEffect = {};
	bool outputDirty = false;
};

namespace
{
	std::string ToLower(std::string text)
	{
		for (char& ch : text)
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

		return text;
	}

	bool ContainsSonyVendorId(const std::string& path)
	{
		return ToLower(path).find("054c") != std::string::npos;
	}

	std::vector<std::string> EnumerateHidPaths()
	{
		std::vector<std::string> paths;

		GUID hidGuid = {};
		HidD_GetHidGuid(&hidGuid);

		const HDEVINFO deviceInfoSet = SetupDiGetClassDevsA(&hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);

		if (deviceInfoSet == INVALID_HANDLE_VALUE)
			return paths;

		SP_DEVICE_INTERFACE_DATA interfaceData = {};
		interfaceData.cbSize = sizeof(interfaceData);

		for (DWORD deviceIndex = 0; SetupDiEnumDeviceInterfaces(deviceInfoSet, nullptr, &hidGuid, deviceIndex, &interfaceData); deviceIndex++)
		{
			DWORD requiredSize = 0;
			SetupDiGetDeviceInterfaceDetailA(deviceInfoSet, &interfaceData, nullptr, 0, &requiredSize, nullptr);

			if (requiredSize < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A))
				continue;

			std::vector<uint8_t> detailBuffer(requiredSize);
			auto* detailData = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_A*>(detailBuffer.data());
			detailData->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);

			if (!SetupDiGetDeviceInterfaceDetailA(deviceInfoSet, &interfaceData, detailData, requiredSize, nullptr, nullptr))
				continue;

			std::string path = detailData->DevicePath;

			if (ContainsSonyVendorId(path))
				paths.push_back(std::move(path));
		}

		SetupDiDestroyDeviceInfoList(deviceInfoSet);
		return paths;
	}

	bool QueryDualSenseInfo(const std::string& path, GamepadType& outType, bool& outIsBluetooth, size_t& outInputSize, size_t& outOutputSize)
	{
		// open with zero access first so we don't lock or disturb non-DualSense Sony HID devices
		const HANDLE queryHandle = CreateFileA(
			path.c_str(),
			0,
			FILE_SHARE_READ | FILE_SHARE_WRITE,
			nullptr,
			OPEN_EXISTING,
			0,
			nullptr);

		if (queryHandle == INVALID_HANDLE_VALUE)
			return false;

		HIDD_ATTRIBUTES attributes = {};
		attributes.Size = sizeof(attributes);

		if (!HidD_GetAttributes(queryHandle, &attributes))
		{
			CloseHandle(queryHandle);
			return false;
		}

		const std::optional<GamepadType> type = DualSenseProtocol::GetDeviceType(attributes.VendorID, attributes.ProductID);

		if (!type)
		{
			CloseHandle(queryHandle);
			return false;
		}

		PHIDP_PREPARSED_DATA preparsedData = nullptr;

		if (!HidD_GetPreparsedData(queryHandle, &preparsedData))
		{
			CloseHandle(queryHandle);
			return false;
		}

		HIDP_CAPS caps = {};
		const NTSTATUS status = HidP_GetCaps(preparsedData, &caps);
		HidD_FreePreparsedData(preparsedData);
		CloseHandle(queryHandle);

		if (status != HIDP_STATUS_SUCCESS)
			return false;

		// skip audio/vendor collections; keep only Generic Desktop / Gamepad
		if (caps.UsagePage != 0x0001 || caps.Usage != 0x0005)
			return false;

		outType = *type;
		outIsBluetooth = caps.InputReportByteLength >= DualSenseProtocol::btInputReportSize
			|| caps.OutputReportByteLength >= DualSenseProtocol::btOutputReportSize;
		outInputSize = (std::max)(static_cast<size_t>(caps.InputReportByteLength), DualSenseProtocol::btInputReportSize);
		outOutputSize = (std::max)(static_cast<size_t>(caps.OutputReportByteLength), DualSenseProtocol::btOutputReportSize);
		return true;
	}

	void EnableBluetoothExtendedReports(HANDLE handle)
	{
		// reading calibration feature report 0x05 switches Bluetooth DualSense into full 0x31 reporting mode
		std::array<uint8_t, DualSenseProtocol::btFeatureCalibrationReportSize> featureReport = {};
		featureReport[0] = DualSenseProtocol::btFeatureCalibrationReportId;
		HidD_GetFeature(handle, featureReport.data(), static_cast<ULONG>(featureReport.size()));
	}
}

DualSenseBackend::DualSenseBackend()
	:
	m_devices()
{
}

DualSenseBackend::~DualSenseBackend()
{
	for (unsigned int index = 0; index < maxGamepads; index++)
		CloseSlot(index, true);
}

GamepadReading DualSenseBackend::Read(unsigned int index)
{
	if (index >= maxGamepads)
		return {};

	if (!m_devices[index] && !TryConnectSlot(index))
		return {};

	Device& device = *m_devices[index];

	if (!PollDevice(device))
	{
		CloseSlot(index, false);
		return {};
	}

	if (device.outputDirty)
		FlushOutput(device, false);

	return device.lastReading;
}

void DualSenseBackend::SetVibration(unsigned int index, float low, float high)
{
	if (index >= maxGamepads || !m_devices[index])
		return;

	Device& device = *m_devices[index];
	device.lowVibration = std::clamp(low, 0.0f, 1.0f);
	device.highVibration = std::clamp(high, 0.0f, 1.0f);
	device.outputDirty = true;

	FlushOutput(device, false);
}

void DualSenseBackend::SetTriggerEffects(unsigned int index, const GamepadTriggerEffect& left, const GamepadTriggerEffect& right)
{
	if (index >= maxGamepads || !m_devices[index])
		return;

	Device& device = *m_devices[index];
	device.leftTriggerEffect = left;
	device.rightTriggerEffect = right;
	device.outputDirty = true;

	FlushOutput(device, false);
}

bool DualSenseBackend::IsPathOpen(const std::string& path) const
{
	for (const std::unique_ptr<Device>& device : m_devices)
		if (device && device->path == path)
			return true;

	return false;
}

bool DualSenseBackend::TryConnectSlot(unsigned int index)
{
	const std::vector<std::string> paths = EnumerateHidPaths();

	for (const std::string& path : paths)
	{
		if (IsPathOpen(path))
			continue;

		GamepadType type = GamepadType::DualSense;
		bool isBluetooth = false;
		size_t inputSize = 0;
		size_t outputSize = 0;

		if (!QueryDualSenseInfo(path, type, isBluetooth, inputSize, outputSize))
			continue;

		const HANDLE handle = CreateFileA(
			path.c_str(),
			GENERIC_READ | GENERIC_WRITE,
			FILE_SHARE_READ | FILE_SHARE_WRITE,
			nullptr,
			OPEN_EXISTING,
			FILE_FLAG_OVERLAPPED,
			nullptr);

		if (handle == INVALID_HANDLE_VALUE)
			continue;

		if (isBluetooth)
			EnableBluetoothExtendedReports(handle);

		auto device = std::make_unique<Device>();
		device->handle = handle;
		device->readEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
		device->writeEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);

		if (device->readEvent == nullptr || device->writeEvent == nullptr)
		{
			if (device->readEvent != nullptr)
				CloseHandle(device->readEvent);

			if (device->writeEvent != nullptr)
				CloseHandle(device->writeEvent);

			CloseHandle(handle);
			continue;
		}

		device->path = path;
		device->type = type;
		device->isBluetooth = isBluetooth;
		device->readBuffer.resize(inputSize);
		device->writeBuffer.resize(outputSize);
		device->lastReading.isConnected = true;
		device->lastReading.type = type;
		device->lastReading.supportsAdaptiveTriggers = !isBluetooth;

		m_devices[index] = std::move(device);
		StartRead(*m_devices[index]);
		return true;
	}

	return false;
}

void DualSenseBackend::CloseSlot(unsigned int index, bool resetDevice)
{
	std::unique_ptr<Device> device = std::move(m_devices[index]);

	if (!device)
		return;

	if (resetDevice && device->handle != INVALID_HANDLE_VALUE)
	{
		const bool needsReset = device->lowVibration != 0.0f
			|| device->highVibration != 0.0f
			|| device->leftTriggerEffect.type != GamepadTriggerEffectType::Off
			|| device->rightTriggerEffect.type != GamepadTriggerEffectType::Off;

		if (needsReset)
		{
			device->lowVibration = 0.0f;
			device->highVibration = 0.0f;
			device->leftTriggerEffect = GamepadTriggerEffect::Off();
			device->rightTriggerEffect = GamepadTriggerEffect::Off();
			device->outputDirty = true;
			FlushOutput(*device, true);
		}
	}

	if (device->handle != INVALID_HANDLE_VALUE)
	{
		CancelIoEx(device->handle, nullptr);

		DWORD bytesTransferred = 0;

		if (device->readPending)
		{
			WaitForSingleObject(device->readEvent, 20);
			GetOverlappedResult(device->handle, &device->readOverlapped, &bytesTransferred, FALSE);
		}

		if (device->writePending)
		{
			WaitForSingleObject(device->writeEvent, 20);
			GetOverlappedResult(device->handle, &device->writeOverlapped, &bytesTransferred, FALSE);
		}

		CloseHandle(device->handle);
	}

	if (device->readEvent != nullptr)
		CloseHandle(device->readEvent);

	if (device->writeEvent != nullptr)
		CloseHandle(device->writeEvent);
}

bool DualSenseBackend::StartRead(Device& device)
{
	ResetEvent(device.readEvent);
	device.readOverlapped = {};
	device.readOverlapped.hEvent = device.readEvent;

	DWORD bytesRead = 0;
	const BOOL ok = ReadFile(
		device.handle,
		device.readBuffer.data(),
		static_cast<DWORD>(device.readBuffer.size()),
		&bytesRead,
		&device.readOverlapped);

	if (ok)
	{
		device.readPending = false;

		if (bytesRead > 0)
		{
			GamepadReading parsed = {};

			if (DualSenseProtocol::ParseInputReport(
				device.readBuffer.data(),
				bytesRead,
				device.isBluetooth,
				device.type,
				device.leftTriggerEffect,
				device.rightTriggerEffect,
				parsed))
			{
				device.lastReading = parsed;
			}
		}

		return true;
	}

	const DWORD error = GetLastError();

	if (error == ERROR_IO_PENDING)
	{
		device.readPending = true;
		return true;
	}

	device.readPending = false;
	return false;
}

bool DualSenseBackend::PollDevice(Device& device)
{
	// drain queued HID reports so we always keep the newest reading without blocking
	constexpr int maxReportsPerPoll = 64;

	for (int i = 0; i < maxReportsPerPoll; i++)
	{
		if (device.readPending)
		{
			DWORD bytesRead = 0;

			if (!GetOverlappedResult(device.handle, &device.readOverlapped, &bytesRead, FALSE))
			{
				const DWORD error = GetLastError();

				if (error == ERROR_IO_INCOMPLETE)
					return true;

				device.readPending = false;
				return false;
			}

			device.readPending = false;

			if (bytesRead > 0)
			{
				GamepadReading parsed = {};

				if (DualSenseProtocol::ParseInputReport(
					device.readBuffer.data(),
					bytesRead,
					device.isBluetooth,
					device.type,
					device.leftTriggerEffect,
					device.rightTriggerEffect,
					parsed))
				{
					device.lastReading = parsed;
				}
			}
		}

		if (!StartRead(device))
			return false;

		if (device.readPending)
			return true;
	}

	return true;
}

void DualSenseBackend::FlushOutput(Device& device, bool waitForCompletion)
{
	if (device.writePending)
	{
		DWORD bytesWritten = 0;

		if (!GetOverlappedResult(device.handle, &device.writeOverlapped, &bytesWritten, waitForCompletion ? TRUE : FALSE))
		{
			const DWORD error = GetLastError();

			if (error == ERROR_IO_INCOMPLETE && !waitForCompletion)
				return;
		}

		device.writePending = false;
	}

	if (!device.outputDirty)
		return;

	const size_t reportSize = DualSenseProtocol::BuildOutputReport(
		device.isBluetooth,
		device.btSequence,
		device.lowVibration,
		device.highVibration,
		device.leftTriggerEffect,
		device.rightTriggerEffect,
		device.writeBuffer.data(),
		device.writeBuffer.size());

	if (reportSize == 0)
	{
		device.outputDirty = false;
		return;
	}

	if (device.isBluetooth)
		device.btSequence = static_cast<uint8_t>((device.btSequence + 1u) & 0x0Fu);

	ResetEvent(device.writeEvent);
	device.writeOverlapped = {};
	device.writeOverlapped.hEvent = device.writeEvent;

	DWORD bytesWritten = 0;
	const BOOL ok = WriteFile(
		device.handle,
		device.writeBuffer.data(),
		static_cast<DWORD>(reportSize),
		&bytesWritten,
		&device.writeOverlapped);

	device.outputDirty = false;

	if (ok)
	{
		device.writePending = false;
		return;
	}

	const DWORD error = GetLastError();

	if (error == ERROR_IO_PENDING)
	{
		device.writePending = true;

		if (waitForCompletion)
		{
			WaitForSingleObject(device.writeEvent, 50);
			GetOverlappedResult(device.handle, &device.writeOverlapped, &bytesWritten, FALSE);
			device.writePending = false;
		}
	}
}
