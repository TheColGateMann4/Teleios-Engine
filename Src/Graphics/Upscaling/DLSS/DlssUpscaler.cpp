#include "DlssUpscaler.h"
#include "Graphics/Core/Graphics.h"
#include "Graphics/Core/CommandList.h"
#include "Graphics/Resources/GraphicsTexture.h"
#include "Macros/ErrorMacros.h"

#include <nvidia-dlss/nvsdk_ngx_helpers.h>

#include <dxgi1_4.h>

#include <algorithm>
#include <cstdio>
#include <mutex>

#pragma comment(lib, "version.lib")

namespace
{
	// identifies the engine to NGX
	constexpr const char* projectId = "6f0c3b52-8d1e-4a57-9c24-1b7e5d3a9f60";
	constexpr const char* engineVersion = "1.0";

	// NGX logs from threads of its own too
	std::mutex logMutex;
	std::string lastLogError;

	void NVSDK_CONV LogMessage(const char* message, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature)
	{
		std::string line = message ? message : "";

		if (line.find("error") == std::string::npos && line.find("Error") == std::string::npos)
			return;

		while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
			line.pop_back();

		const std::scoped_lock lock(logMutex);
		lastLogError = std::move(line);
	}

	std::string GetResultText(NVSDK_NGX_Result result)
	{
		const char* name = "unknown result";

		switch (result)
		{
			case NVSDK_NGX_Result_Success: name = "Success"; break;
			case NVSDK_NGX_Result_Fail: name = "Fail"; break;
			case NVSDK_NGX_Result_FAIL_FeatureNotSupported: name = "FeatureNotSupported"; break;
			case NVSDK_NGX_Result_FAIL_PlatformError: name = "PlatformError"; break;
			case NVSDK_NGX_Result_FAIL_FeatureAlreadyExists: name = "FeatureAlreadyExists"; break;
			case NVSDK_NGX_Result_FAIL_FeatureNotFound: name = "FeatureNotFound"; break;
			case NVSDK_NGX_Result_FAIL_InvalidParameter: name = "InvalidParameter"; break;
			case NVSDK_NGX_Result_FAIL_ScratchBufferTooSmall: name = "ScratchBufferTooSmall"; break;
			case NVSDK_NGX_Result_FAIL_NotInitialized: name = "NotInitialized"; break;
			case NVSDK_NGX_Result_FAIL_UnsupportedInputFormat: name = "UnsupportedInputFormat"; break;
			case NVSDK_NGX_Result_FAIL_RWFlagMissing: name = "RWFlagMissing"; break;
			case NVSDK_NGX_Result_FAIL_MissingInput: name = "MissingInput"; break;
			case NVSDK_NGX_Result_FAIL_UnableToInitializeFeature: name = "UnableToInitializeFeature"; break;
			case NVSDK_NGX_Result_FAIL_OutOfDate: name = "OutOfDate"; break;
			case NVSDK_NGX_Result_FAIL_OutOfGPUMemory: name = "OutOfGPUMemory"; break;
			case NVSDK_NGX_Result_FAIL_UnsupportedFormat: name = "UnsupportedFormat"; break;
			case NVSDK_NGX_Result_FAIL_UnableToWriteToAppDataPath: name = "UnableToWriteToAppDataPath"; break;
			case NVSDK_NGX_Result_FAIL_UnsupportedParameter: name = "UnsupportedParameter"; break;
			case NVSDK_NGX_Result_FAIL_Denied: name = "Denied"; break;
			case NVSDK_NGX_Result_FAIL_NotImplemented: name = "NotImplemented"; break;
			default: break;
		}

		char code[16] = {};
		std::snprintf(code, sizeof(code), " (0x%08X)", static_cast<unsigned int>(result));

		std::string text = std::string("NGX ") + name + code;

		const std::scoped_lock lock(logMutex);

		if (NVSDK_NGX_FAILED(result) && !lastLogError.empty())
			text += ", " + lastLogError;

		return text;
	}

	void ThrowIfFailed(const char* call, NVSDK_NGX_Result result)
	{
		if (NVSDK_NGX_FAILED(result))
		{
			const std::string message = std::string(call) + " failed: " + GetResultText(result);
			THROW_INTERNAL_ERROR(message.c_str());
		}
	}

	UpscalerSupport GetSupportOfResult(NVSDK_NGX_Result result)
	{
		if (result == NVSDK_NGX_Result_FAIL_FeatureNotSupported)
			return UpscalerSupport::WrongAdapter;
		if (result == NVSDK_NGX_Result_FAIL_FeatureNotFound)
			return UpscalerSupport::MissingRuntime;
		if (result == NVSDK_NGX_Result_FAIL_OutOfDate)
			return UpscalerSupport::OutdatedDriver;
		if (result == NVSDK_NGX_Result_FAIL_PlatformError)
			return UpscalerSupport::OutdatedSystem;

		return UpscalerSupport::Failed;
	}

	std::wstring GetExecutableFolder()
	{
		std::wstring path(32768, L'\0');
		path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));

		return path.substr(0, path.find_last_of(L"\\/"));
	}

	bool IsNvidiaDevice(ID3D12Device* device)
	{
		Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
		Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
		DXGI_ADAPTER_DESC1 description = {};

		if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))
			|| FAILED(factory->EnumAdapterByLuid(device->GetAdapterLuid(), IID_PPV_ARGS(&adapter)))
			|| FAILED(adapter->GetDesc1(&description)))
			return true; // NGX will tell

		return description.VendorId == 0x10DE;
	}

	std::string GetFileVersion(const std::wstring& path)
	{
		DWORD handle = 0;
		const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
		std::vector<char> data(size);
		VS_FIXEDFILEINFO* info = nullptr;
		UINT infoSize = 0;

		if (size == 0 || !GetFileVersionInfoW(path.c_str(), 0, size, data.data())
			|| !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &infoSize) || !info)
			return "unknown";

		std::string version = std::to_string(HIWORD(info->dwFileVersionMS)) + "." + std::to_string(LOWORD(info->dwFileVersionMS))
			+ "." + std::to_string(HIWORD(info->dwFileVersionLS));

		if (LOWORD(info->dwFileVersionLS) != 0)
			version += "." + std::to_string(LOWORD(info->dwFileVersionLS));

		return version;
	}

	NVSDK_NGX_PerfQuality_Value GetNgxQuality(UpscalerQuality quality)
	{
		switch (quality)
		{
			case UpscalerQuality::NativeAA: return NVSDK_NGX_PerfQuality_Value_DLAA;
			case UpscalerQuality::Quality: return NVSDK_NGX_PerfQuality_Value_MaxQuality;
			case UpscalerQuality::Balanced: return NVSDK_NGX_PerfQuality_Value_Balanced;
			case UpscalerQuality::Performance: return NVSDK_NGX_PerfQuality_Value_MaxPerf;
			case UpscalerQuality::UltraPerformance: return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
			case UpscalerQuality::Auto:
			case UpscalerQuality::Count:
			default:
				THROW_INTERNAL_ERROR("DLSS was asked for a quality which wasn't resolved");
		}
	}

	NVSDK_NGX_DLSS_Hint_Render_Preset GetNgxPreset(DlssPreset preset)
	{
		switch (preset)
		{
			case DlssPreset::E: return NVSDK_NGX_DLSS_Hint_Render_Preset_E;
			case DlssPreset::F: return NVSDK_NGX_DLSS_Hint_Render_Preset_F;
			case DlssPreset::J: return NVSDK_NGX_DLSS_Hint_Render_Preset_J;
			case DlssPreset::K: return NVSDK_NGX_DLSS_Hint_Render_Preset_K;
			case DlssPreset::L: return NVSDK_NGX_DLSS_Hint_Render_Preset_L;
			case DlssPreset::M: return NVSDK_NGX_DLSS_Hint_Render_Preset_M;
			case DlssPreset::Default:
			case DlssPreset::Count:
			default:
				return NVSDK_NGX_DLSS_Hint_Render_Preset_Default;
		}
	}
}

std::unique_ptr<DlssUpscaler> DlssUpscaler::Create(Graphics& graphics, UpscalerSupport& support, std::string& details)
{
	std::unique_ptr<DlssUpscaler> upscaler(new DlssUpscaler());

	support = upscaler->Initialize(graphics, details);

	if (support != UpscalerSupport::Supported)
		return nullptr;

	return upscaler;
}

UpscalerSupport DlssUpscaler::Initialize(Graphics& graphics, std::string& details)
{
	const std::wstring folder = GetExecutableFolder();
	const std::wstring runtime = folder + L"\\nvngx_dlss.dll";

	if (GetFileAttributesW(runtime.c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		details = "nvngx_dlss.dll is missing beside the executable";
		return UpscalerSupport::MissingRuntime;
	}

	ID3D12Device* device = graphics.GetDeviceResources().GetDevice();

	if (!IsNvidiaDevice(device))
	{
		details = "DLSS needs an NVIDIA RTX card";
		return UpscalerSupport::WrongAdapter;
	}

	// NGX writes into this folder
	wchar_t dataFolder[MAX_PATH + 1] = {};

	if (GetTempPathW(MAX_PATH + 1, dataFolder) == 0)
	{
		details = "there is no temporary folder";
		return UpscalerSupport::Failed;
	}

	const wchar_t* const searchPaths[] = { folder.c_str() };

	NVSDK_NGX_FeatureCommonInfo featureInfo = {};
	featureInfo.PathListInfo.Path = searchPaths;
	featureInfo.PathListInfo.Length = 1;
	featureInfo.LoggingInfo.LoggingCallback = LogMessage;
	featureInfo.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_ON;
	featureInfo.LoggingInfo.DisableOtherLoggingSinks = true; // no log files beside the program

	{
		const std::scoped_lock lock(logMutex);
		lastLogError.clear();
	}

	NVSDK_NGX_Result result = NVSDK_NGX_D3D12_Init_with_ProjectID(projectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, engineVersion, dataFolder, device, &featureInfo);

	if (NVSDK_NGX_FAILED(result))
	{
		details = GetResultText(result);
		return GetSupportOfResult(result);
	}

	pDevice = device;

	result = NVSDK_NGX_D3D12_GetCapabilityParameters(&m_pParameters);

	if (NVSDK_NGX_FAILED(result))
	{
		m_pParameters = nullptr;
		details = GetResultText(result);
		return GetSupportOfResult(result);
	}

	int needsUpdatedDriver = 0;
	m_pParameters->Get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needsUpdatedDriver);

	if (needsUpdatedDriver)
	{
		int major = 0;
		int minor = 0;
		m_pParameters->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &major);
		m_pParameters->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &minor);

		details = "needs driver " + std::to_string(major) + "." + std::to_string(minor) + " or newer";
		return UpscalerSupport::OutdatedDriver;
	}

	int available = 0;
	m_pParameters->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);

	if (!available)
	{
		int initResult = NVSDK_NGX_Result_Fail;
		m_pParameters->Get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &initResult);

		details = GetResultText(static_cast<NVSDK_NGX_Result>(initResult));
		return GetSupportOfResult(static_cast<NVSDK_NGX_Result>(initResult));
	}

	m_version = GetFileVersion(runtime);

	return UpscalerSupport::Supported;
}

DlssUpscaler::~DlssUpscaler()
{
	ReleaseFeature();

	if (m_pParameters)
		NVSDK_NGX_D3D12_DestroyParameters(m_pParameters);

	if (pDevice)
		NVSDK_NGX_D3D12_Shutdown1(pDevice.Get());
}

UpscalerType DlssUpscaler::GetType() const
{
	return UpscalerType::DLSS;
}

std::string DlssUpscaler::GetVersion() const
{
	return m_version;
}

std::optional<UpscalerResolution> DlssUpscaler::GetResolution(DirectX::XMUINT2 outputSize, UpscalerQuality quality)
{
	UpscalerResolution resolution = {};
	float sharpness = 0.0f;

	ThrowIfFailed("asking DLSS for render sizes", NGX_DLSS_GET_OPTIMAL_SETTINGS(m_pParameters, outputSize.x, outputSize.y, GetNgxQuality(quality),
		&resolution.optimal.x, &resolution.optimal.y, &resolution.maximum.x, &resolution.maximum.y, &resolution.minimum.x, &resolution.minimum.y, &sharpness));

	if (resolution.optimal.x == 0 || resolution.optimal.y == 0)
		return std::nullopt;

	return resolution;
}

void DlssUpscaler::Configure(Graphics& graphics, const UpscalerConfiguration& configuration)
{
	const DlssSettings& settings = configuration.settings.dlss;

	NVSDK_NGX_Parameter_SetI(m_pParameters, NVSDK_NGX_Parameter_FreeMemOnReleaseFeature, settings.freeMemoryOnRelease ? 1 : 0);

	ReleaseFeature();

	const std::pair<const char*, UpscalerQuality> presetParameters[] =
	{
		{ NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, UpscalerQuality::NativeAA },
		{ NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality, UpscalerQuality::Quality },
		{ NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, UpscalerQuality::Balanced },
		{ NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance, UpscalerQuality::Performance },
		{ NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance, UpscalerQuality::UltraPerformance }
	};

	for (const auto& [name, quality] : presetParameters)
		NVSDK_NGX_Parameter_SetUI(m_pParameters, name, GetNgxPreset(settings.presets[DlssSettings::GetPresetIndex(quality)]));

	m_configuration = configuration;

	// the optimal size of the mode, unless the scene is drawn larger than that
	const std::optional<UpscalerResolution> resolution = GetResolution(configuration.outputSize, configuration.quality);
	THROW_INTERNAL_ERROR_IF("DLSS doesn't offer the quality which it is configured with", !resolution);

	m_createSize = { std::max(resolution->optimal.x, configuration.renderSize.x), std::max(resolution->optimal.y, configuration.renderSize.y) };
}

void DlssUpscaler::Evaluate(Graphics& graphics, CommandList* commandList, const UpscalerInputs& inputs)
{
	if (!m_pFeature)
		CreateFeature(commandList);

	NVSDK_NGX_D3D12_DLSS_Eval_Params evaluation = {};
	evaluation.Feature.pInColor = inputs.color->GetResource();
	evaluation.Feature.pInOutput = inputs.output->GetResource();
	evaluation.pInDepth = inputs.depth->GetResource();
	evaluation.pInMotionVectors = inputs.velocity->GetResource();
	evaluation.pInExposureTexture = inputs.exposure ? inputs.exposure->GetResource() : nullptr;
	evaluation.InExposureScale = inputs.exposureScale;
	evaluation.InJitterOffsetX = inputs.jitter.x;
	evaluation.InJitterOffsetY = inputs.jitter.y;
	evaluation.InRenderSubrectDimensions = { m_configuration.renderSize.x, m_configuration.renderSize.y };
	evaluation.InReset = inputs.resetHistory;

	// velocity is in UV, last frame minus this one, DLSS wants render pixels
	evaluation.InMVScaleX = static_cast<float>(m_configuration.renderSize.x);
	evaluation.InMVScaleY = static_cast<float>(m_configuration.renderSize.y);
	evaluation.InFrameTimeDeltaInMsec = inputs.frameTime;

	ThrowIfFailed("evaluating DLSS", NGX_D3D12_EVALUATE_DLSS_EXT(commandList->Get(), m_pFeature, m_pParameters, &evaluation));
}

UpscalerStatistics DlssUpscaler::GetStatistics()
{
	UpscalerStatistics statistics;
	unsigned long long bytes = 0;

	if (NVSDK_NGX_SUCCEED(NGX_DLSS_GET_STATS(m_pParameters, &bytes)))
		statistics.gpuMemory = bytes;

	return statistics;
}

void DlssUpscaler::CreateFeature(CommandList* commandList)
{
	NVSDK_NGX_DLSS_Create_Params creation = {};
	creation.Feature.InWidth = m_createSize.x;
	creation.Feature.InHeight = m_createSize.y;
	creation.Feature.InTargetWidth = m_configuration.outputSize.x;
	creation.Feature.InTargetHeight = m_configuration.outputSize.y;
	creation.Feature.InPerfQualityValue = GetNgxQuality(m_configuration.quality);

	creation.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;

	if (m_configuration.settings.exposure == UpscalerExposure::Automatic)
		creation.InFeatureCreateFlags |= NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;

	const NVSDK_NGX_Result result = NGX_D3D12_CREATE_DLSS_EXT(commandList->Get(), 1, 1, &m_pFeature, m_pParameters, &creation);

	if (NVSDK_NGX_FAILED(result))
		m_pFeature = nullptr;

	ThrowIfFailed("creating DLSS", result);
}

void DlssUpscaler::ReleaseFeature()
{
	if (m_pFeature)
		NVSDK_NGX_D3D12_ReleaseFeature(m_pFeature);

	m_pFeature = nullptr;
}
