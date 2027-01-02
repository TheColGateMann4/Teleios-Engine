#include "PhysicsBodyEditing.h"

#include "Assets/ModelContent.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/ComponentDescriptions.h"
#include "Scene/EditReferences.h"
#include "Scene/MeshGeometry.h"
#include "Scene/ModelData.h"
#include "Scene/ModelShapes.h"
#include "Scene/PhysicsJoints.h"
#include "Scene/Components/HierarchyComponent.h"
#include "Scene/Components/MeshSourceComponent.h"
#include "Scene/Components/ModelComponent.h"
#include "Scene/Components/PhysicsComponent.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Scene/Components/TransformComponent.h"

#include <cfloat>
#include <cmath>
#include <cstring>

namespace
{
	using DirectX::CXMMATRIX;
	using DirectX::FXMVECTOR;
	using DirectX::XMFLOAT3;
	using DirectX::XMFLOAT4;
	using DirectX::XMLoadFloat3;
	using DirectX::XMLoadFloat4;
	using DirectX::XMMatrixScaling;
	using DirectX::XMQuaternionLength;
	using DirectX::XMQuaternionNormalize;
	using DirectX::XMStoreFloat3;
	using DirectX::XMStoreFloat4;
	using DirectX::XMVECTOR;
	using DirectX::XMVector3Transform;
	using DirectX::XMVectorAdd;
	using DirectX::XMVectorGetX;
	using DirectX::XMVectorMax;
	using DirectX::XMVectorMin;
	using DirectX::XMVectorReplicate;
	using DirectX::XMVectorScale;
	using DirectX::XMVectorSet;
	using DirectX::XMVectorSubtract;

	// as scene files check them: PhysX asserts on inertia which is not finite
	constexpr float smallestSize = 0.0001f;
	constexpr float largestSize = 1.0e6f;
	constexpr float largestPosition = 1.0e9f;

	// of a body which is fit to a flat mesh
	constexpr float flatHalfExtent = 0.005f;

	enum class ShapeKind
	{
		Box,
		Sphere,
		Capsule,
		Pyramid,
		Compound,

		// from the mesh of the model of the entity
		ModelMesh,
		ModelConvex,
		ModelConvexParts,

		// can't be typed in, only kept
		Convex,
		Mesh,
		HeightField
	};

	struct EditedPart
	{
		ShapeKind kind = ShapeKind::Box;
		XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
		float radius = 0.5f;
		float height = 2.0f;
		XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		std::optional<float> friction;
		std::optional<float> restitution;
		std::uint64_t reference = 0;
	};

	struct EditedShape
	{
		ShapeKind kind = ShapeKind::Box;
		XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f }; // box and pyramid
		float radius = 0.5f; // sphere and capsule
		float height = 2.0f; // capsule
		std::vector<EditedPart> parts; // compound
		std::uint64_t reference = 0;
	};

	struct EditedBody
	{
		EditedShape shape;
		PhysicsMotionType motionType = PhysicsMotionType::Static;
		std::uint32_t layer = 0;
		bool isTrigger = false;
		bool reportsContacts = false;
		float friction = 0.6f;
		float restitution = 0.0f;

		// of dynamic and kinematic bodies
		float mass = 1.0f;
		float linearDamping = 0.0f;
		float angularDamping = 0.05f;
		bool gravityEnabled = true;
		PhysicsAxisLock lockedAxes;
		std::optional<XMFLOAT3> centerOfMass; // empty: from the shape
		XMFLOAT3 linearVelocity = { 0.0f, 0.0f, 0.0f };
		XMFLOAT3 angularVelocity = { 0.0f, 0.0f, 0.0f };
	};

	void Describe(EnumBuilder<ShapeKind>& type)
	{
		type.SetName("BodyShapeKind");
		type.Value("Box", ShapeKind::Box);
		type.Value("Sphere", ShapeKind::Sphere);
		type.Value("Capsule", ShapeKind::Capsule);
		type.Value("Pyramid", ShapeKind::Pyramid);
		type.Value("Compound", ShapeKind::Compound);
		type.Value("ModelMesh", ShapeKind::ModelMesh);
		type.Value("ModelConvex", ShapeKind::ModelConvex);
		type.Value("ModelConvexParts", ShapeKind::ModelConvexParts);
		type.Value("Convex", ShapeKind::Convex);
		type.Value("Mesh", ShapeKind::Mesh);
		type.Value("HeightField", ShapeKind::HeightField);
	}

	void Describe(TypeBuilder<EditedPart>& type)
	{
		type.SetName("BodyShapePart");
		type.Field("kind", &EditedPart::kind);
		type.Field("halfExtents", &EditedPart::halfExtents).SetLimits(0.0, largestSize);
		type.Field("radius", &EditedPart::radius).SetLimits(0.0, largestSize);
		type.Field("height", &EditedPart::height).SetLimits(0.0, largestSize);
		type.Field("position", &EditedPart::position).SetLimits(-largestSize, largestSize);
		type.Field("rotation", &EditedPart::rotation).SetLimits(-largestSize, largestSize);
		type.Field("friction", &EditedPart::friction).SetLimits(0.0, FLT_MAX);
		type.Field("restitution", &EditedPart::restitution).SetLimits(0.0, 1.0);
		type.Field("reference", &EditedPart::reference);
	}

	void Describe(TypeBuilder<EditedShape>& type)
	{
		type.SetName("BodyShape");
		type.Field("kind", &EditedShape::kind);
		type.Field("halfExtents", &EditedShape::halfExtents).SetLimits(0.0, largestSize);
		type.Field("radius", &EditedShape::radius).SetLimits(0.0, largestSize);
		type.Field("height", &EditedShape::height).SetLimits(0.0, largestSize);
		type.Field("parts", &EditedShape::parts);
		type.Field("reference", &EditedShape::reference);
	}

	void Describe(TypeBuilder<EditedBody>& type)
	{
		type.SetName("PhysicsBodyDescription");
		type.Field("shape", &EditedBody::shape);
		type.Field("motionType", &EditedBody::motionType);
		type.Field("layer", &EditedBody::layer).SetLimits(0.0, 31.0);
		type.Field("isTrigger", &EditedBody::isTrigger);
		type.Field("reportsContacts", &EditedBody::reportsContacts);
		type.Field("friction", &EditedBody::friction).SetLimits(0.0, FLT_MAX);
		type.Field("restitution", &EditedBody::restitution).SetLimits(0.0, 1.0);
		type.Field("mass", &EditedBody::mass).SetLimits(1.0e-6, 1.0e12);
		type.Field("linearDamping", &EditedBody::linearDamping).SetLimits(0.0, FLT_MAX);
		type.Field("angularDamping", &EditedBody::angularDamping).SetLimits(0.0, FLT_MAX);
		type.Field("gravityEnabled", &EditedBody::gravityEnabled);
		type.Field("lockedAxes", &EditedBody::lockedAxes);
		type.Field("centerOfMass", &EditedBody::centerOfMass).SetLimits(-largestPosition, largestPosition);
		type.Field("linearVelocity", &EditedBody::linearVelocity).SetLimits(-FLT_MAX, FLT_MAX);
		type.Field("angularVelocity", &EditedBody::angularVelocity).SetLimits(-FLT_MAX, FLT_MAX);
	}

	EditReferences<PhysicsShape>& GetShapes()
	{
		static EditReferences<PhysicsShape> shapes;

		return shapes;
	}

	bool IsSimple(ShapeKind kind)
	{
		return kind <= ShapeKind::Pyramid;
	}

	bool IsFromModel(ShapeKind kind)
	{
		return kind >= ShapeKind::ModelMesh && kind <= ShapeKind::ModelConvexParts;
	}

	// those which only their object can give again
	bool IsKept(ShapeKind kind)
	{
		return kind >= ShapeKind::ModelMesh;
	}

	template<class T>
	bool IsSameBytes(const T& first, const T& second)
	{
		return std::memcmp(&first, &second, sizeof(T)) == 0;
	}

	// the sizes which the kind of a shape doesn't have are filled from its bounds, so that another kind starts from them
	template<class T>
	void FillSizes(T& edited, const PhysicsShape& shape)
	{
		const PhysicsShapeType type = shape.GetType();

		if (type == PhysicsShapeType::Box || type == PhysicsShapeType::Pyramid)
		{
			const XMFLOAT3 half = type == PhysicsShapeType::Box ? static_cast<const PhysicsBoxShape&>(shape).GetHalfExtents()
				: static_cast<const PhysicsPyramidShape&>(shape).GetHalfExtents();

			edited.halfExtents = half;
			edited.radius = (std::max)(half.x, half.z);
			edited.height = half.y * 2.0f;
		}
		else if (type == PhysicsShapeType::Sphere)
		{
			const float radius = static_cast<const PhysicsSphereShape&>(shape).GetRadius();

			edited.halfExtents = { radius, radius, radius };
			edited.radius = radius;
			edited.height = radius * 2.0f;
		}
		else if (type == PhysicsShapeType::Capsule)
		{
			const PhysicsCapsuleShape& capsule = static_cast<const PhysicsCapsuleShape&>(shape);

			edited.radius = capsule.GetRadius();
			edited.height = capsule.GetHeight();
			edited.halfExtents = { edited.radius, edited.height * 0.5f, edited.radius };
		}
	}

	ShapeKind GetKind(const PhysicsShape& shape)
	{
		if (const std::optional<ModelShapeDescription> model = ModelShapes::FindDescription(shape))
		{
			if (model->type == ModelShapeType::Mesh)
				return ShapeKind::ModelMesh;

			return model->type == ModelShapeType::Convex ? ShapeKind::ModelConvex : ShapeKind::ModelConvexParts;
		}

		constexpr std::pair<PhysicsShapeType, ShapeKind> kinds[] =
		{
			{ PhysicsShapeType::Box, ShapeKind::Box },
			{ PhysicsShapeType::Sphere, ShapeKind::Sphere },
			{ PhysicsShapeType::Capsule, ShapeKind::Capsule },
			{ PhysicsShapeType::Pyramid, ShapeKind::Pyramid },
			{ PhysicsShapeType::Compound, ShapeKind::Compound },
			{ PhysicsShapeType::Convex, ShapeKind::Convex },
			{ PhysicsShapeType::Mesh, ShapeKind::Mesh }
		};

		for (const auto& [type, kind] : kinds)
			if (type == shape.GetType())
				return kind;

		return ShapeKind::HeightField;
	}

	EditedShape DescribeShape(const std::shared_ptr<const PhysicsShape>& shape)
	{
		EditedShape edited;
		edited.kind = GetKind(*shape);
		edited.reference = GetShapes().Keep(shape);

		FillSizes(edited, *shape);

		if (edited.kind != ShapeKind::Compound)
			return edited;

		for (const PhysicsCompoundPart& part : static_cast<const PhysicsCompoundShape&>(*shape).GetParts())
		{
			EditedPart& editedPart = edited.parts.emplace_back();
			editedPart.kind = GetKind(*part.shape);
			editedPart.reference = GetShapes().Keep(part.shape);
			editedPart.position = part.position;
			editedPart.rotation = part.rotation;
			editedPart.friction = part.friction;
			editedPart.restitution = part.restitution;

			FillSizes(editedPart, *part.shape);
		}

		// what another kind starts from
		if (!edited.parts.empty())
		{
			edited.halfExtents = edited.parts.front().halfExtents;
			edited.radius = edited.parts.front().radius;
			edited.height = edited.parts.front().height;
		}

		return edited;
	}

	// only what the kind uses
	template<class T>
	bool IsSameSize(const T& first, const T& second)
	{
		if (first.kind == ShapeKind::Box || first.kind == ShapeKind::Pyramid)
			return IsSameBytes(first.halfExtents, second.halfExtents);

		if (first.kind == ShapeKind::Sphere)
			return first.radius == second.radius;

		return first.kind != ShapeKind::Capsule || (first.radius == second.radius && first.height == second.height);
	}

	bool IsSamePart(const EditedPart& first, const EditedPart& second)
	{
		return first.kind == second.kind && IsSameSize(first, second) && (IsSimple(first.kind) || first.reference == second.reference)
			&& IsSameBytes(first.position, second.position) && IsSameBytes(first.rotation, second.rotation)
			&& first.friction == second.friction && first.restitution == second.restitution;
	}

	// the wanted shape is the one which 'shape' describes
	bool Matches(const EditedShape& wanted, const EditedShape& shape)
	{
		if (wanted.kind != shape.kind || !IsSameSize(wanted, shape))
			return false;

		if (wanted.kind == ShapeKind::Compound)
			return std::ranges::equal(wanted.parts, shape.parts, IsSamePart);

		return !IsKept(wanted.kind) || wanted.reference == shape.reference;
	}

	void CheckSize(float size)
	{
		THROW_INTERNAL_ERROR_IF("A size of the shape is out of range", !(size >= smallestSize && size <= largestSize));
	}

	template<class T>
	std::shared_ptr<const PhysicsShape> BuildSimple(const T& edited)
	{
		if (edited.kind == ShapeKind::Box || edited.kind == ShapeKind::Pyramid)
		{
			CheckSize(edited.halfExtents.x);
			CheckSize(edited.halfExtents.y);
			CheckSize(edited.halfExtents.z);

			if (edited.kind == ShapeKind::Box)
				return std::make_shared<PhysicsBoxShape>(edited.halfExtents);

			return std::make_shared<PhysicsPyramidShape>(edited.halfExtents);
		}

		CheckSize(edited.radius);

		if (edited.kind == ShapeKind::Sphere)
			return std::make_shared<PhysicsSphereShape>(edited.radius);

		CheckSize(edited.height);

		return std::make_shared<PhysicsCapsuleShape>(edited.radius, edited.height);
	}

	std::shared_ptr<const PhysicsShape> BuildPart(const EditedPart& edited)
	{
		if (IsSimple(edited.kind))
		{
			std::shared_ptr<const PhysicsShape> known = GetShapes().Find(edited.reference);

			if (known != nullptr && GetKind(*known) == edited.kind)
			{
				EditedPart same = edited;
				FillSizes(same, *known);

				if (IsSameSize(edited, same))
					return known;
			}

			return BuildSimple(edited);
		}

		std::shared_ptr<const PhysicsShape> known = GetShapes().Find(edited.reference);

		THROW_INTERNAL_ERROR_IF("A part of this kind can't be typed in, it can only be kept", known == nullptr || GetKind(*known) != edited.kind);

		return known;
	}

	XMFLOAT4 Normalize(const XMFLOAT4& rotation)
	{
		const XMVECTOR quaternion = XMLoadFloat4(&rotation);
		const float length = XMVectorGetX(XMQuaternionLength(quaternion));

		THROW_INTERNAL_ERROR_IF("A rotation of a part of the shape has no length", !(length > 0.001f));

		// kept as it is if it only differs by rounding
		if (std::fabs(length - 1.0f) < 0.00001f)
			return rotation;

		XMFLOAT4 result;
		XMStoreFloat4(&result, XMQuaternionNormalize(quaternion));

		return result;
	}

	// the shape of a body whose fields are 'wanted'. The objects which are there are kept if they fit, so that shared
	// shapes stay shared
	std::shared_ptr<const PhysicsShape> ResolveShape(const EditedShape& wanted, const std::shared_ptr<const PhysicsShape>& current,
		const Registry& registry, Entity entity)
	{
		const EditedShape now = DescribeShape(current);

		// the one which the object names comes first, so that undo brings it back
		if (const std::shared_ptr<const PhysicsShape> known = GetShapes().Find(wanted.reference))
			if (Matches(wanted, DescribeShape(known)))
				return known;

		if (Matches(wanted, now))
			return current;

		if (IsSimple(wanted.kind))
			return BuildSimple(wanted);

		if (wanted.kind == ShapeKind::Compound)
		{
			std::vector<EditedPart> parts = wanted.parts;

			// a shape which becomes a compound is its first part
			if (parts.empty() && now.kind != ShapeKind::Compound)
			{
				EditedPart& part = parts.emplace_back();
				part.kind = IsSimple(now.kind) ? now.kind : ShapeKind::Box;
				part.halfExtents = now.halfExtents;
				part.radius = now.radius;
				part.height = now.height;
				part.reference = IsSimple(now.kind) ? now.reference : 0;
			}

			THROW_INTERNAL_ERROR_IF("A compound needs at least one part", parts.empty());

			std::vector<PhysicsCompoundPart> built;

			for (const EditedPart& part : parts)
			{
				THROW_INTERNAL_ERROR_IF("A compound can't be a part of one", part.kind == ShapeKind::Compound);

				built.push_back({ BuildPart(part), part.position, Normalize(part.rotation), part.friction, part.restitution });
			}

			return std::make_shared<PhysicsCompoundShape>(std::move(built));
		}

		if (IsFromModel(wanted.kind))
		{
			const ModelShapeType type = wanted.kind == ShapeKind::ModelMesh ? ModelShapeType::Mesh
				: wanted.kind == ShapeKind::ModelConvex ? ModelShapeType::Convex : ModelShapeType::ConvexParts;

			THROW_INTERNAL_ERROR_IF("The entity has no model to take a shape from", !registry.Has<ModelComponent>(entity));

			return ModelShapes::GetShared(registry, entity, type);
		}

		THROW_INTERNAL_ERROR("A shape of this kind can't be typed in, it can only be kept");
	}

	struct Bounds
	{
		XMVECTOR low = XMVectorReplicate(FLT_MAX);
		XMVECTOR high = XMVectorReplicate(-FLT_MAX);

		void Add(FXMVECTOR point)
		{
			low = XMVectorMin(low, point);
			high = XMVectorMax(high, point);
		}

		void AddBox(const XMFLOAT3& boxLow, const XMFLOAT3& boxHigh, CXMMATRIX matrix)
		{
			for (unsigned int corner = 0; corner < 8; corner++)
				Add(XMVector3Transform(XMVectorSet(corner & 1 ? boxHigh.x : boxLow.x, corner & 2 ? boxHigh.y : boxLow.y,
					corner & 4 ? boxHigh.z : boxLow.z, 0.0f), matrix));
		}

		bool IsEmpty() const
		{
			return XMVectorGetX(low) > XMVectorGetX(high);
		}
	};

	XMFLOAT3 GetPrimitiveHalfExtents(const PrimitiveDescription& shape)
	{
		if (shape.type == PrimitiveType::Sphere)
			return { shape.radius, shape.radius, shape.radius };

		if (shape.type == PrimitiveType::Capsule)
			return { shape.radius, (std::max)(shape.height * 0.5f, shape.radius), shape.radius };

		if (shape.type == PrimitiveType::Plane)
			return { shape.halfExtents.x, 0.0f, shape.halfExtents.z };

		return shape.halfExtents;
	}

	void AddPoints(Bounds& bounds, const MeshSource& source, CXMMATRIX matrix)
	{
		if (source.type == MeshSourceType::Primitive)
		{
			const XMFLOAT3 half = GetPrimitiveHalfExtents(source.primitive);
			bounds.AddBox({ -half.x, -half.y, -half.z }, half, matrix);
		}
		else if (source.type == MeshSourceType::Generated && source.geometry != nullptr)
		{
			for (const MeshVertex& vertex : source.geometry->GetVertices())
				bounds.Add(XMVector3Transform(XMLoadFloat3(&vertex.position), matrix));
		}
		else if (source.type == MeshSourceType::ModelMesh)
		{
			// a model which can't be loaded gives no bounds
			try
			{
				const std::shared_ptr<const ModelData> model = ModelContent::LoadShared(source.path);

				if (source.node >= model->nodes.size() || source.mesh >= model->nodes[source.node].meshes.size())
					return;

				for (const XMFLOAT3& position : model->meshes[model->nodes[source.node].meshes[source.mesh]].positions)
					bounds.Add(XMVector3Transform(XMVectorScale(XMLoadFloat3(&position), source.importScale), matrix));
			}
			catch (const ErrorHandler::InternalException&)
			{
			}
		}
	}

	// of the meshes of the entity and of those below it
	void AddMeshBounds(Bounds& bounds, const Registry& registry, Entity entity, CXMMATRIX matrix)
	{
		if (const MeshSourceComponent* sources = registry.TryGet<MeshSourceComponent>(entity))
			for (const MeshSource& source : sources->meshes)
				AddPoints(bounds, source, matrix);

		if (const HierarchyComponent* hierarchy = registry.TryGet<HierarchyComponent>(entity))
			for (const Entity child : hierarchy->children)
				AddMeshBounds(bounds, registry, child, registry.Get<TransformComponent>(child).CalculateLocalTransform() * matrix);
	}

	float Clamp(float size)
	{
		return std::clamp(size, flatHalfExtent, largestSize);
	}

	// a shape around the meshes of the entity, as large as it is drawn: the scale of the transform counts, which the
	// body itself ignores
	std::shared_ptr<const PhysicsShape> FitShape(const Scene& scene, Entity entity)
	{
		const Registry& registry = scene.GetRegistry();
		const XMFLOAT3 scale = registry.Get<TransformComponent>(entity).GetScale();
		const XMFLOAT3 size = { std::fabs(scale.x), std::fabs(scale.y), std::fabs(scale.z) };

		const PrimitiveComponent* primitive = registry.TryGet<PrimitiveComponent>(entity);
		const HierarchyComponent& hierarchy = registry.Get<HierarchyComponent>(entity);

		// basic shapes have a matching body
		if (primitive != nullptr && hierarchy.children.empty())
		{
			const PrimitiveDescription& shape = primitive->description;
			const XMFLOAT3 half = GetPrimitiveHalfExtents(shape);
			const XMFLOAT3 scaled = { Clamp(half.x * size.x), Clamp(half.y * size.y), Clamp(half.z * size.z) };
			const float across = (std::max)(size.x, size.z);

			if (shape.type == PrimitiveType::Sphere)
				return std::make_shared<PhysicsSphereShape>(Clamp(shape.radius * (std::max)({ size.x, size.y, size.z })));

			if (shape.type == PrimitiveType::Capsule)
				return std::make_shared<PhysicsCapsuleShape>(Clamp(shape.radius * across), Clamp(shape.height * size.y));

			if (shape.type == PrimitiveType::Pyramid)
				return std::make_shared<PhysicsPyramidShape>(scaled);

			return std::make_shared<PhysicsBoxShape>(scaled);
		}

		Bounds bounds;
		AddMeshBounds(bounds, registry, entity, XMMatrixScaling(scale.x, scale.y, scale.z));

		if (bounds.IsEmpty())
			return std::make_shared<PhysicsBoxShape>(XMFLOAT3(0.5f, 0.5f, 0.5f));

		XMFLOAT3 half, center;
		XMStoreFloat3(&half, XMVectorScale(XMVectorSubtract(bounds.high, bounds.low), 0.5f));
		XMStoreFloat3(&center, XMVectorScale(XMVectorAdd(bounds.high, bounds.low), 0.5f));

		std::shared_ptr<const PhysicsShape> box = std::make_shared<PhysicsBoxShape>(XMFLOAT3(Clamp(half.x), Clamp(half.y), Clamp(half.z)));

		if (std::fabs(center.x) < 0.001f && std::fabs(center.y) < 0.001f && std::fabs(center.z) < 0.001f)
			return box;

		// a mesh whose origin is not in its middle
		return std::make_shared<PhysicsCompoundShape>(std::vector<PhysicsCompoundPart>{ { std::move(box), center } });
	}

	EditedBody DescribeBody(const PhysicsComponent& physics)
	{
		const PhysicsBody& body = *physics.body;
		const PhysicsBodyDescription& description = physics.description;

		EditedBody edited;
		edited.shape = DescribeShape(description.shape);
		edited.motionType = body.GetMotionType();
		edited.layer = body.GetLayer();
		edited.isTrigger = body.IsTrigger();
		edited.reportsContacts = description.reportsContacts;
		edited.friction = description.friction;
		edited.restitution = description.restitution;
		edited.centerOfMass = description.centerOfMass;

		// a static body has none of these, its description keeps them for when it moves again
		if (edited.motionType == PhysicsMotionType::Static)
		{
			edited.mass = description.mass;
			edited.linearDamping = description.linearDamping;
			edited.angularDamping = description.angularDamping;
			edited.gravityEnabled = description.gravityEnabled;
			edited.lockedAxes = description.lockedAxes;

			return edited;
		}

		edited.mass = body.GetMass();
		edited.linearDamping = body.GetLinearDamping();
		edited.angularDamping = body.GetAngularDamping();
		edited.gravityEnabled = body.GetGravityEnabled();
		edited.lockedAxes = body.GetLockedAxes();

		if (edited.centerOfMass)
			edited.centerOfMass = body.GetCenterOfMass();

		if (edited.motionType == PhysicsMotionType::Dynamic)
		{
			edited.linearVelocity = body.GetLinearVelocity();
			edited.angularVelocity = body.GetAngularVelocity();
		}

		return edited;
	}

	bool IsSameCenter(const std::optional<XMFLOAT3>& first, const std::optional<XMFLOAT3>& second)
	{
		return first.has_value() == second.has_value() && (!first || IsSameBytes(*first, *second));
	}

	void Apply(Scene& scene, Entity entity, ObjectReader& reader, const SceneLoadContext& context)
	{
		Registry& registry = scene.GetRegistry();
		PhysicsComponent& physics = registry.Get<PhysicsComponent>(entity);

		const EditedBody before = DescribeBody(physics);
		EditedBody edited = before;
		EditDetail::Read(reader, edited);

		const std::shared_ptr<const PhysicsShape> shape = ResolveShape(edited.shape, physics.description.shape, registry, entity);

		const bool isStatic = edited.motionType == PhysicsMotionType::Static;
		const bool isDynamic = edited.motionType == PhysicsMotionType::Dynamic;

		PhysicsBodyDescription description = physics.description;
		description.shape = shape;
		description.motionType = edited.motionType;
		description.layer = edited.layer;
		description.isTrigger = edited.isTrigger;
		description.reportsContacts = edited.reportsContacts;
		description.friction = edited.friction;
		description.restitution = edited.restitution;
		description.mass = edited.mass;
		description.linearDamping = edited.linearDamping;
		description.angularDamping = edited.angularDamping;
		description.gravityEnabled = edited.gravityEnabled;
		description.lockedAxes = edited.lockedAxes;
		description.centerOfMass = edited.centerOfMass;

		// PhysX can't change these on a living body
		const bool isNew = shape != physics.description.shape || edited.motionType != before.motionType || edited.layer != before.layer
			|| edited.isTrigger != before.isTrigger || edited.reportsContacts != before.reportsContacts
			|| edited.friction != before.friction || edited.restitution != before.restitution
			|| !IsSameCenter(edited.centerOfMass, before.centerOfMass);

		TransformComponent& transform = registry.Get<TransformComponent>(entity);

		if (isNew)
		{
			THROW_INTERNAL_ERROR_IF("Changing this of a body needs a physics world", context.physics == nullptr);

			PhysicsPose pose;

			if (before.motionType != PhysicsMotionType::Static)
				pose = PhysicsBodyEditing::GetSavedPose(physics);
			else
			{
				pose.position = transform.GetPosition();
				XMStoreFloat4(&pose.rotation, transform.GetQuaternionRotation());
			}

			if (!isStatic)
				for (const float value : { pose.position.x, pose.position.y, pose.position.z })
				{
					THROW_INTERNAL_ERROR_IF("Position of a moving physics body is out of range", !(std::fabs(value) <= largestPosition));
				}

			description.position = pose.position;
			description.rotation = pose.rotation;
			description.userData = entity.ToUserData();

			// throws for what can't be made, the body which is there stays then
			std::unique_ptr<PhysicsBody> body = context.physics->CreateBody(description);

			if (isDynamic)
			{
				body->SetLinearVelocity(edited.linearVelocity);
				body->SetAngularVelocity(edited.angularVelocity);
			}

			physics.body = std::move(body);
			physics.description = std::move(description);

			// exactly the pose, the one of the body may differ by rounding
			if (before.motionType != PhysicsMotionType::Static)
				PhysicsBodyEditing::Move(scene, entity, pose.position, pose.rotation);
			else
			{
				physics.previousPose = pose;
				physics.appliedPose = pose;
			}

			// those of the old body and to it are detached
			PhysicsJoints::Reconnect(scene, *context.physics, entity);

			return;
		}

		physics.description = std::move(description);

		if (isStatic)
			return;

		PhysicsBody& body = *physics.body;

		if (edited.mass != before.mass)
			body.SetMass(edited.mass);

		if (edited.linearDamping != before.linearDamping)
			body.SetLinearDamping(edited.linearDamping);

		if (edited.angularDamping != before.angularDamping)
			body.SetAngularDamping(edited.angularDamping);

		if (edited.gravityEnabled != before.gravityEnabled)
			body.SetGravityEnabled(edited.gravityEnabled);

		if (!IsSameBytes(edited.lockedAxes, before.lockedAxes))
			body.SetLockedAxes(edited.lockedAxes);

		if (isDynamic && !IsSameBytes(edited.linearVelocity, before.linearVelocity))
			body.SetLinearVelocity(edited.linearVelocity);

		if (isDynamic && !IsSameBytes(edited.angularVelocity, before.angularVelocity))
			body.SetAngularVelocity(edited.angularVelocity);
	}

	bool IsNear(float first, float second, float scale)
	{
		return std::fabs(first - second) <= 8.0f * FLT_EPSILON * scale;
	}
}

PhysicsPose PhysicsBodyEditing::GetSavedPose(const PhysicsComponent& physics)
{
	const PhysicsPose pose = physics.body->GetPose();

	return IsSamePose(pose, physics.previousPose) ? physics.previousPose : pose;
}

bool PhysicsBodyEditing::IsSamePose(const PhysicsPose& pose, const PhysicsPose& known)
{
	const float scale = (std::max)({ 1.0f, std::fabs(pose.position.x), std::fabs(pose.position.y), std::fabs(pose.position.z) });

	return IsNear(pose.position.x, known.position.x, scale) && IsNear(pose.position.y, known.position.y, scale)
		&& IsNear(pose.position.z, known.position.z, scale)
		&& IsNear(pose.rotation.x, known.rotation.x, 1.0f) && IsNear(pose.rotation.y, known.rotation.y, 1.0f)
		&& IsNear(pose.rotation.z, known.rotation.z, 1.0f) && IsNear(pose.rotation.w, known.rotation.w, 1.0f);
}

void PhysicsBodyEditing::Move(Scene& scene, Entity entity, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation)
{
	PhysicsComponent& physics = scene.GetRegistry().Get<PhysicsComponent>(entity);
	TransformComponent& transform = scene.GetRegistry().Get<TransformComponent>(entity);

	const PhysicsPose from = GetSavedPose(physics);

	physics.body->SetPose(position, rotation);
	PhysicsJoints::FollowBody(scene.GetRegistry(), entity, from, { position, rotation });

	// replaces a target which is still pending
	if (physics.body->GetMotionType() == PhysicsMotionType::Kinematic)
		physics.body->SetKinematicTarget(position, rotation);

	physics.previousPose = { position, rotation };
	physics.appliedPose = physics.previousPose;

	// only what differs, so that an unmoved entity is not marked as moved
	const DirectX::XMFLOAT3 shownPosition = transform.GetPosition();
	DirectX::XMFLOAT4 shownRotation;
	DirectX::XMStoreFloat4(&shownRotation, transform.GetQuaternionRotation());

	if (!IsSameBytes(shownPosition, position))
		transform.SetPosition(position);

	if (!IsSameBytes(shownRotation, rotation))
		transform.SetQuaternionRotation(DirectX::XMLoadFloat4(&rotation));
}

void PhysicsBodyEditing::Extend(ComponentType& type)
{
	type.description = &GetType<EditedBody>();
	type.hiddenFields = { "reference" };

	type.save = [](const Scene& scene, Entity entity, ObjectWriter& writer)
		{
			writer.Write(DescribeBody(scene.GetRegistry().Get<PhysicsComponent>(entity)));
		};

	type.apply = Apply;

	type.findAddProblem = [](const Scene& scene, Entity entity) -> std::string
		{
			const HierarchyComponent* hierarchy = scene.GetRegistry().TryGet<HierarchyComponent>(entity);

			if (hierarchy != nullptr && !hierarchy->parent.IsNull())
				return "An entity below a parent can't have a physics body";

			return {};
		};

	// a static box around the meshes
	type.add = [](Scene& scene, Entity entity, const SceneLoadContext& context)
		{
			THROW_INTERNAL_ERROR_IF("A physics body needs a physics world", context.physics == nullptr);

			PhysicsBodyDescription description;
			description.shape = FitShape(scene, entity);
			description.motionType = PhysicsMotionType::Static;

			scene.AddPhysicsBody(entity, *context.physics, std::move(description));
			PhysicsJoints::Reconnect(scene, *context.physics, entity);
		};

	type.remove = [](Scene& scene, Entity entity, const SceneLoadContext&) { scene.GetRegistry().Remove<PhysicsComponent>(entity); };
}
