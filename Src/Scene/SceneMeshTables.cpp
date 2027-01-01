#include "SceneMeshTables.h"

void MeshGeometryTable::Write(SceneTableWriter& context, const MeshGeometry& geometry)
{
	PacketWriter& writer = context.writer.GetValues();

	SceneTables::WriteBlock(writer, geometry.GetVertices());
	SceneTables::WriteBlock(writer, geometry.GetIndices());
	SceneTables::WriteBlock(writer, geometry.GetColors());
}

std::shared_ptr<MeshGeometry> MeshGeometryTable::Read(SceneTableReader& context)
{
	PacketReader& reader = context.reader.GetValues();

	MeshGeometryDescription description;
	description.vertices = SceneTables::ReadBlock<MeshVertex>(reader);
	description.indices = SceneTables::ReadBlock<std::uint32_t>(reader);
	description.colors = SceneTables::ReadBlock<DirectX::XMFLOAT4>(reader);

	if (std::string problem = MeshGeometry::FindProblem(description); !problem.empty())
	{
		context.Refuse(std::move(problem));
		return nullptr;
	}

	// tables hand out objects which can be changed, this one has no way to
	return std::const_pointer_cast<MeshGeometry>(MeshGeometry::Create(std::move(description)));
}
