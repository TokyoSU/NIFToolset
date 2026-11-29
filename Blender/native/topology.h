#pragma once
#include "effects.h"
#include <assimp/mesh.h>
#include <ostream>
// Write the indexed source mesh before interchange-format vertex welding.
void writeTopology(Json &json, std::ostream &buffer, const aiMesh &mesh);
