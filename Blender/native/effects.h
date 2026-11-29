#pragma once
#include "MeshExtractor.h"
#include <NiSequenceData.h>
#include <rapidjson/ostreamwrapper.h>
#include <rapidjson/writer.h>
using Json = rapidjson::Writer<rapidjson::OStreamWrapper>;
void writeSequenceEffects(Json &json, NiSequenceData *sequence);
void writeAttachedEffects(Json &json, const NodeIndexMap &nodes);
