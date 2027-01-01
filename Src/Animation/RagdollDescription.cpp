#include "RagdollDescription.h"

#include "Animation/AnimationPose.h"
#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"
#include "Serialization/TypeDescription.h"

#include <algorithm>
#include <limits>

using DirectX::XMFLOAT3;
using DirectX::XMMATRIX;
using DirectX::XMVECTOR;

void Describe(EnumBuilder<RagdollShape>& type)
{
	type.SetName("RagdollShape");
	type.Value("Capsule", RagdollShape::Capsule);
	type.Value("Box", RagdollShape::Box);
	type.Value("Sphere", RagdollShape::Sphere);
}

void Describe(TypeBuilder<RagdollLimits>& type)
{
	type.SetName("RagdollLimits");
	type.Field("lower", &RagdollLimits::lower);
	type.Field("upper", &RagdollLimits::upper);
}

void Describe(TypeBuilder<RagdollBody>& type)
{
	type.SetName("RagdollBody");
	type.Field("joint", &RagdollBody::joint);
	type.Field("shape", &RagdollBody::shape);
	type.Field("position", &RagdollBody::position);
	type.Field("rotation", &RagdollBody::rotation);
	type.Field("radius", &RagdollBody::radius);
	type.Field("height", &RagdollBody::height);
	type.Field("halfExtents", &RagdollBody::halfExtents);
	type.Field("mass", &RagdollBody::mass);
	type.Field("twistAxis", &RagdollBody::twistAxis);
	type.Field("swingAxis", &RagdollBody::swingAxis);
	type.Field("swingY", &RagdollBody::swingY);
	type.Field("swingZ", &RagdollBody::swingZ);
	type.Field("twist", &RagdollBody::twist);
}

void Describe(TypeBuilder<RagdollDescription>& type)
{
	type.SetName("Ragdoll");
	type.Field("bodies", &RagdollDescription::bodies);
	type.Field("scale", &RagdollDescription::scale);
	type.Field("friction", &RagdollDescription::friction);
	type.Field("linearDamping", &RagdollDescription::linearDamping);
	type.Field("angularDamping", &RagdollDescription::angularDamping);
}

RagdollBody* RagdollDescription::Find(const std::string& joint)
{
	const auto found = std::ranges::find(bodies, joint, &RagdollBody::joint);

	return found == bodies.end() ? nullptr : &*found;
}

const RagdollBody* RagdollDescription::Find(const std::string& joint) const
{
	const auto found = std::ranges::find(bodies, joint, &RagdollBody::joint);

	return found == bodies.end() ? nullptr : &*found;
}

XMMATRIX GetJointFrame(DirectX::FXMMATRIX matrix)
{
	const auto orDefault = [](XMVECTOR vector, XMVECTOR fallback)
		{
			return DirectX::XMVectorGetX(DirectX::XMVector3LengthSq(vector)) > 1.0e-20f ? DirectX::XMVector3Normalize(vector) : fallback;
		};

	// mirrored and sheared matrices give a right handed frame too
	const XMVECTOR x = orDefault(matrix.r[0], DirectX::g_XMIdentityR0);
	XMVECTOR y = DirectX::XMVectorSubtract(matrix.r[1], DirectX::XMVectorMultiply(x, DirectX::XMVector3Dot(x, matrix.r[1])));
	y = orDefault(y, DirectX::XMVector3Normalize(DirectX::XMVector3Orthogonal(x)));

	XMMATRIX frame;
	frame.r[0] = DirectX::XMVectorSetW(x, 0.0f);
	frame.r[1] = DirectX::XMVectorSetW(y, 0.0f);
	frame.r[2] = DirectX::XMVectorSetW(DirectX::XMVector3Cross(x, y), 0.0f);
	frame.r[3] = DirectX::XMVectorSetW(matrix.r[3], 1.0f);

	return frame;
}

namespace
{
	constexpr float pi = DirectX::XM_PI;

	struct Vector
	{
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;

		Vector operator+(const Vector& other) const { return { x + other.x, y + other.y, z + other.z }; }
		Vector operator-(const Vector& other) const { return { x - other.x, y - other.y, z - other.z }; }
		Vector operator*(float value) const { return { x * value, y * value, z * value }; }
		float Dot(const Vector& other) const { return x * other.x + y * other.y + z * other.z; }
		Vector Cross(const Vector& other) const { return { y * other.z - z * other.y, z * other.x - x * other.z, x * other.y - y * other.x }; }
		float Length() const { return std::sqrt(Dot(*this)); }

		Vector Normalized(const Vector& fallback = { 0.0f, 1.0f, 0.0f }) const
		{
			const float length = Length();

			return length > 1.0e-6f ? *this * (1.0f / length) : fallback;
		}

		XMFLOAT3 ToFloat3() const { return { x, y, z }; }
	};

	Vector ToVector(XMVECTOR value)
	{
		XMFLOAT3 result;
		DirectX::XMStoreFloat3(&result, value);

		return { result.x, result.y, result.z };
	}

	XMVECTOR Load(const Vector& value)
	{
		return DirectX::XMVectorSet(value.x, value.y, value.z, 0.0f);
	}

	struct Bounds
	{
		Vector min = { FLT_MAX, FLT_MAX, FLT_MAX };
		Vector max = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

		void Add(const Vector& point)
		{
			min = { (std::min)(min.x, point.x), (std::min)(min.y, point.y), (std::min)(min.z, point.z) };
			max = { (std::max)(max.x, point.x), (std::max)(max.y, point.y), (std::max)(max.z, point.z) };
		}

		float GetLargestSide() const
		{
			return (std::max)({ max.x - min.x, max.y - min.y, max.z - min.z, 0.0f });
		}
	};

	// a joint which gets a body
	struct Part
	{
		std::uint32_t joint = 0;
		int parent = -1; // of the parts
		std::vector<int> children;
		std::vector<Vector> points; // in model space
		Vector position; // of the joint
		Vector centroid;
		Vector direction; // along the bone
		bool isBranching = false; // has two or more parts below it which do not form one chain
		int size = 1; // parts of this one and below
	};

	Vector GetCentroid(const std::vector<Vector>& points, const Vector& fallback)
	{
		if (points.empty())
			return fallback;

		Vector sum;

		for (const Vector& point : points)
			sum = sum + point;

		return sum * (1.0f / static_cast<float>(points.size()));
	}

	// the range which leaves out the farthest few values on both sides
	std::pair<float, float> GetRange(std::vector<float>& values)
	{
		if (values.empty())
			return { 0.0f, 0.0f };

		std::ranges::sort(values);

		const std::size_t skipped = values.size() * 3 / 100;

		return { values[skipped], values[values.size() - 1 - skipped] };
	}

	std::vector<Part> FindParts(const Skeleton& skeleton, const std::vector<std::vector<Vector>>& jointPoints,
		const std::vector<Vector>& positions, float minSize)
	{
		const std::uint32_t count = skeleton.GetJointCount();

		std::vector<std::vector<Vector>> clusters = jointPoints;
		std::vector<bool> hasPart(count, false);

		// children come after their parents, so each joint has what its small children gave it
		for (std::uint32_t i = count; i-- > 0;)
		{
			if (clusters[i].empty())
				continue;

			Bounds bounds;
			bounds.Add(positions[i]);

			for (const Vector& point : clusters[i])
				bounds.Add(point);

			const std::uint32_t parent = skeleton.GetJoints()[i].parent;

			if (bounds.GetLargestSide() >= minSize)
				hasPart[i] = true;
			else if (parent != Joint::none)
				clusters[parent].insert(clusters[parent].end(), clusters[i].begin(), clusters[i].end());
		}

		std::vector<Part> parts;
		std::vector<int> partOfJoint(count, -1);

		for (std::uint32_t i = 0; i < count; i++)
		{
			if (!hasPart[i])
				continue;

			Part part;
			part.joint = i;
			part.points = std::move(clusters[i]);
			part.position = positions[i];
			part.centroid = GetCentroid(part.points, positions[i]);

			for (std::uint32_t above = skeleton.GetJoints()[i].parent; above != Joint::none; above = skeleton.GetJoints()[above].parent)
				if (partOfJoint[above] != -1)
				{
					part.parent = partOfJoint[above];
					break;
				}

			partOfJoint[i] = static_cast<int>(parts.size());
			parts.push_back(std::move(part));
		}

		return parts;
	}

	// makes a single tree of the parts and fills what depends on it
	void ConnectParts(std::vector<Part>& parts)
	{
		const auto countSizes = [&]()
			{
				for (Part& part : parts)
					part.size = 1;

				for (std::size_t i = parts.size(); i-- > 0;)
					if (parts[i].parent != -1)
						parts[static_cast<std::size_t>(parts[i].parent)].size += parts[i].size;
			};

		countSizes();

		int root = -1;

		for (std::size_t i = 0; i < parts.size(); i++)
			if (parts[i].parent == -1 && (root == -1 || parts[i].size > parts[static_cast<std::size_t>(root)].size))
				root = static_cast<int>(i);

		// the others without a part above them hang on the root
		for (std::size_t i = 0; i < parts.size(); i++)
			if (parts[i].parent == -1 && static_cast<int>(i) != root)
				parts[i].parent = root;

		for (std::size_t i = 0; i < parts.size(); i++)
			if (parts[i].parent != -1)
				parts[static_cast<std::size_t>(parts[i].parent)].children.push_back(static_cast<int>(i));

		// the root goes first, so that it is the first body
		const std::function<bool(int)> markBranching = [&](int index)
			{
				Part& part = parts[static_cast<std::size_t>(index)];
				bool isBranching = part.children.size() > 1;

				for (const int child : part.children)
					isBranching |= markBranching(child);

				part.isBranching = isBranching;

				return isBranching;
			};

		markBranching(root);
	}

	int FindRoot(const std::vector<Part>& parts)
	{
		for (std::size_t i = 0; i < parts.size(); i++)
			if (parts[i].parent == -1)
				return static_cast<int>(i);

		return 0;
	}

	Vector GetPerpendicular(const Vector& axis)
	{
		const Vector other = std::abs(axis.x) < 0.9f ? Vector{ 1.0f, 0.0f, 0.0f } : Vector{ 0.0f, 0.0f, 1.0f };

		return (other - axis * axis.Dot(other)).Normalized();
	}

	// the shape of a part, in model space relative to its joint
	struct Shape
	{
		RagdollShape type = RagdollShape::Capsule;
		Vector x, y, z; // axes
		Vector center;
		float radius = 0.0f;
		float height = 0.0f;
		Vector halfExtents;
		float volume = 0.0f;
	};

	Shape FitShape(const Part& part, const std::vector<Part>& parts, float wholeSize)
	{
		Shape shape;
		shape.y = part.direction;

		const Vector first = GetPerpendicular(shape.y);
		const Vector second = first.Cross(shape.y);

		// the wider side of the cross section is along x
		float uu = 0.0f;
		float vv = 0.0f;
		float uv = 0.0f;

		for (const Vector& point : part.points)
		{
			const float u = (point - part.centroid).Dot(first);
			const float v = (point - part.centroid).Dot(second);
			uu += u * u;
			vv += v * v;
			uv += u * v;
		}

		const float angle = 0.5f * std::atan2(2.0f * uv, uu - vv);
		shape.x = first * std::cos(angle) + second * std::sin(angle);
		shape.z = shape.x.Cross(shape.y);

		std::vector<float> along, across, depth;

		for (const Vector& point : part.points)
		{
			const Vector offset = point - part.position;
			along.push_back(offset.Dot(shape.y));
			across.push_back(offset.Dot(shape.x));
			depth.push_back(offset.Dot(shape.z));
		}

		const auto [alongLow, alongHigh] = GetRange(along);
		const auto [acrossLow, acrossHigh] = GetRange(across);
		const auto [depthLow, depthHigh] = GetRange(depth);

		const float minRadius = wholeSize * 0.012f;
		const float halfWidth = (std::max)((acrossHigh - acrossLow) * 0.5f, minRadius);
		const float halfDepth = (std::max)((depthHigh - depthLow) * 0.5f, minRadius);
		const float radius = (halfWidth + halfDepth) * 0.5f * 0.85f;

		float from = alongLow;
		float to = alongHigh;

		// a bone with one part below it reaches to its joint
		if (part.children.size() == 1)
		{
			const float length = (parts[static_cast<std::size_t>(part.children.front())].position - part.position).Dot(shape.y);

			if (length > minRadius)
			{
				from = std::clamp(alongLow, -0.1f * length, 0.15f * length);
				to = length;
			}
		}

		const float length = (std::max)(to - from, minRadius * 2.0f);
		const float middle = (from + to) * 0.5f;

		shape.center = shape.y * middle + shape.x * ((acrossLow + acrossHigh) * 0.5f) + shape.z * ((depthLow + depthHigh) * 0.5f);

		if ((std::max)(halfWidth, halfDepth) > 1.6f * (std::min)(halfWidth, halfDepth))
		{
			shape.type = RagdollShape::Box;
			shape.halfExtents = { halfWidth * 0.85f, length * 0.5f, halfDepth * 0.85f };
			shape.volume = 8.0f * shape.halfExtents.x * shape.halfExtents.y * shape.halfExtents.z;
		}
		else if (length < 2.3f * radius)
		{
			shape.type = RagdollShape::Sphere;
			shape.radius = (length * 0.5f + radius) * 0.5f;
			shape.volume = 4.0f / 3.0f * pi * shape.radius * shape.radius * shape.radius;
		}
		else
		{
			shape.type = RagdollShape::Capsule;
			shape.radius = (std::min)(radius, length * 0.35f);
			shape.height = length;
			shape.volume = pi * shape.radius * shape.radius * (length - 2.0f * shape.radius) + 4.0f / 3.0f * pi * shape.radius * shape.radius * shape.radius;
		}

		return shape;
	}

	// limits of one joint, in model space of the bind pose
	struct Limits
	{
		Vector swingAxis;
		RagdollLimits swingY = { -0.6f, 0.6f };
		RagdollLimits swingZ = { -0.6f, 0.6f };
		RagdollLimits twist = { -0.3f, 0.3f };
	};

	void SetSwing(Limits& limits, float swing, float twist)
	{
		limits.swingY = { -swing, swing };
		limits.swingZ = { -swing, swing };
		limits.twist = { -twist, twist };
	}

	std::vector<Limits> FindLimits(const std::vector<Part>& parts, const Bounds& whole)
	{
		std::vector<Limits> result(parts.size());

		for (std::size_t i = 0; i < parts.size(); i++)
		{
			result[i].swingAxis = GetPerpendicular(parts[i].direction);

			if (parts[i].isBranching)
				SetSwing(result[i], 0.35f, 0.25f);
		}

		const Vector& root = parts[static_cast<std::size_t>(FindRoot(parts))].position;
		const float wholeSize = (whole.max - whole.min).Length();
		const Vector middle = (whole.min + whole.max) * 0.5f;

		// the side on which the two halves of the body lie, from how far apart the parts below one joint are
		float spreadX = 0.0f;
		float spreadZ = 0.0f;

		for (const Part& part : parts)
			for (std::size_t a = 0; a < part.children.size(); a++)
				for (std::size_t b = a + 1; b < part.children.size(); b++)
				{
					const Vector offset = parts[static_cast<std::size_t>(part.children[a])].position - parts[static_cast<std::size_t>(part.children[b])].position;
					spreadX += std::abs(offset.x);
					spreadZ += std::abs(offset.z);
				}

		const Vector side = spreadX >= spreadZ ? Vector{ 1.0f, 0.0f, 0.0f } : Vector{ 0.0f, 0.0f, 1.0f };

		// feet stick out forwards
		Vector forward;

		for (const Part& part : parts)
		{
			if (!part.children.empty() || part.position.y > whole.min.y + 0.15f * (whole.max.y - whole.min.y))
				continue;

			Vector toe = part.centroid - part.position;
			toe.y = 0.0f;
			forward = forward + (toe - side * side.Dot(toe));
		}

		const bool hasForward = forward.Length() > 0.015f * wholeSize;
		forward = forward.Normalized({});

		// chains of parts which branch no more: limbs, necks and tails
		for (std::size_t start = 0; start < parts.size(); start++)
		{
			if (parts[start].isBranching || parts[start].parent == -1 || !parts[static_cast<std::size_t>(parts[start].parent)].isBranching)
				continue;

			std::vector<int> chain = { static_cast<int>(start) };

			while (!parts[static_cast<std::size_t>(chain.back())].children.empty())
				chain.push_back(parts[static_cast<std::size_t>(chain.back())].children.front());

			const Part& last = parts[static_cast<std::size_t>(chain.back())];
			const Vector end = last.position + (last.centroid - last.position) * 2.0f;
			// legs may be close to the middle, such as the front legs of an animal, but they reach the ground
			const bool isLimb = std::abs((end - middle).Dot(side)) > 0.04f * wholeSize || end.y < whole.min.y + 0.12f * (whole.max.y - whole.min.y);

			if (!isLimb)
			{
				for (const int index : chain)
					SetSwing(result[static_cast<std::size_t>(index)], 0.5f, 0.4f);

				continue;
			}

			const bool isLeg = end.y < root.y - 0.25f * (root.y - whole.min.y);

			SetSwing(result[static_cast<std::size_t>(chain.front())], isLeg ? 1.0f : 1.3f, 0.4f);

			// knee or elbow: the joint with the most of the chain on both sides
			std::vector<float> lengths;
			float total = 0.0f;

			for (std::size_t k = 0; k < chain.size(); k++)
			{
				const Vector next = k + 1 < chain.size() ? parts[static_cast<std::size_t>(chain[k + 1])].position : end;
				lengths.push_back((next - parts[static_cast<std::size_t>(chain[k])].position).Length());
				total += lengths.back();
			}

			std::size_t bending = 0;
			float best = 0.0f;
			float before = 0.0f;

			for (std::size_t k = 1; k < chain.size(); k++)
			{
				before += lengths[k - 1];

				if (const float shorter = (std::min)(before, total - before); shorter > best)
				{
					best = shorter;
					bending = k;
				}
			}

			for (std::size_t k = 1; k < chain.size(); k++)
			{
				const Part& part = parts[static_cast<std::size_t>(chain[k])];
				Limits& limits = result[static_cast<std::size_t>(chain[k])];

				const Vector above = (part.position - parts[static_cast<std::size_t>(part.parent)].position).Normalized(parts[static_cast<std::size_t>(part.parent)].direction);
				const float bend = std::acos(std::clamp(above.Dot(part.direction), -1.0f, 1.0f));

				if (bend > 0.25f)
				{
					// bent in the bind pose, so this is the way it bends
					limits.swingAxis = above.Cross(part.direction).Normalized(limits.swingAxis);
					limits.swingY = { (std::max)(-bend - 0.1f, -2.8f), k == bending ? (std::max)(2.3f - bend, 0.7f) : 0.7f };
					limits.swingZ = { -0.12f, 0.12f };
					limits.twist = { -0.2f, 0.2f };
				}
				else if (k == bending && hasForward)
				{
					const Vector target = isLeg ? forward * -1.0f : forward;
					Vector axis = part.direction.Cross(target);

					if (axis.Length() < 0.2f)
						axis = part.direction.Cross(Vector{ 0.0f, 1.0f, 0.0f });

					limits.swingAxis = axis.Normalized(limits.swingAxis);
					limits.swingY = { -0.1f, 2.3f };
					limits.swingZ = { -0.12f, 0.12f };
					limits.twist = { -0.2f, 0.2f };
				}
				else
					SetSwing(limits, k == bending ? 1.0f : 0.5f, 0.25f);
			}
		}

		return result;
	}
}

RagdollDescription CreateRagdollDescription(const AnimationSet& animations,
	std::span<const std::vector<XMFLOAT3>> jointPoints, const RagdollGenerationOptions& options)
{
	const Skeleton& skeleton = animations.skeleton;
	const std::uint32_t count = skeleton.GetJointCount();

	THROW_INTERNAL_ERROR_IF("A ragdoll needs one list of points for each joint", jointPoints.size() != count);

	AnimationPose pose;
	pose.SetBindPose(skeleton);

	std::vector<XMMATRIX> matrices;
	pose.CalculateModelMatrices(skeleton, matrices);

	std::vector<XMMATRIX> frames(count);
	std::vector<Vector> positions(count);
	std::vector<std::vector<Vector>> points(count);
	Bounds whole;

	for (std::uint32_t i = 0; i < count; i++)
	{
		frames[i] = GetJointFrame(matrices[i]);
		positions[i] = ToVector(frames[i].r[3]);

		for (const XMFLOAT3& point : jointPoints[i])
		{
			points[i].push_back(ToVector(DirectX::XMVector3Transform(DirectX::XMLoadFloat3(&point), frames[i])));
			whole.Add(points[i].back());
		}
	}

	THROW_INTERNAL_ERROR_IF("A ragdoll needs the vertices of a skin", whole.GetLargestSide() <= 0.0f);

	const float wholeSize = (whole.max - whole.min).Length();

	std::vector<Part> parts;

	// small parts are merged until there are few enough
	for (float minSize = options.minPartSize * wholeSize;; minSize *= 1.2f)
	{
		parts = FindParts(skeleton, points, positions, minSize);

		if (parts.size() <= (std::max)(options.maxBodies, std::size_t(1)))
			break;
	}

	THROW_INTERNAL_ERROR_IF("A ragdoll found no part of the skin which is large enough", parts.empty());

	ConnectParts(parts);

	for (Part& part : parts)
	{
		Vector direction;

		// towards the part with the most below it, a leaf towards its vertices
		if (!part.children.empty())
		{
			const int next = *std::ranges::max_element(part.children, {}, [&](int child) { return parts[static_cast<std::size_t>(child)].size; });
			direction = parts[static_cast<std::size_t>(next)].position - part.position;
		}

		if (direction.Length() < 0.01f * wholeSize)
			direction = part.centroid - part.position;

		if (direction.Length() < 0.01f * wholeSize && part.parent != -1)
			direction = part.position - parts[static_cast<std::size_t>(part.parent)].position;

		part.direction = direction.Normalized();
	}

	const std::vector<Limits> limits = FindLimits(parts, whole);

	std::vector<Shape> shapes;
	float volume = 0.0f;

	for (const Part& part : parts)
	{
		shapes.push_back(FitShape(part, parts, wholeSize));
		volume += shapes.back().volume;
	}

	const float total = std::clamp(volume * options.density * options.worldScale * options.worldScale * options.worldScale, 1.0f, 2000.0f);

	RagdollDescription description;
	description.scale = animations.scale;

	// the root first
	std::vector<std::size_t> order = { static_cast<std::size_t>(FindRoot(parts)) };

	for (std::size_t i = 0; i < parts.size(); i++)
		if (i != order.front())
			order.push_back(i);

	for (const std::size_t i : order)
	{
		const Part& part = parts[i];
		const Shape& shape = shapes[i];

		const XMVECTOR toJoint = DirectX::XMQuaternionInverse(DirectX::XMQuaternionRotationMatrix(frames[part.joint]));

		const auto toFrame = [&](const Vector& value)
			{
				return ToVector(DirectX::XMVector3Rotate(Load(value), toJoint)).ToFloat3();
			};

		XMMATRIX basis = DirectX::XMMatrixIdentity();
		basis.r[0] = Load(shape.x);
		basis.r[1] = Load(shape.y);
		basis.r[2] = Load(shape.z);

		RagdollBody& body = description.bodies.emplace_back();
		body.joint = skeleton.GetJoints()[part.joint].name;
		body.shape = shape.type;
		body.position = toFrame(shape.center);
		DirectX::XMStoreFloat4(&body.rotation, DirectX::XMQuaternionNormalize(
			DirectX::XMQuaternionMultiply(DirectX::XMQuaternionRotationMatrix(basis), toJoint)));
		body.radius = shape.radius;
		body.height = shape.height;
		body.halfExtents = shape.halfExtents.ToFloat3();
		// small parts are not so light that the heavy ones throw them around
		body.mass = (std::max)(total * shape.volume / volume, total * 0.025f);
		body.twistAxis = toFrame(part.direction);
		body.swingAxis = toFrame(limits[i].swingAxis);
		body.swingY = limits[i].swingY;
		body.swingZ = limits[i].swingZ;
		body.twist = limits[i].twist;
	}

	return description;
}
