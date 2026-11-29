#include "effects.h"
#include "ExportNaming.h"
#include <NiEvaluatorSPData.h>
#include <NiInterpController.h>
#include <NiInterpolator.h>
#include <NiScratchPad.h>
#include <cmath>
#include <stdexcept>
using namespace std;

void writeSequenceEffects(Json &j, NiSequenceData *seq) {
  const double frequency =
      abs(seq->GetFrequency()) > 0.00001 ? abs(seq->GetFrequency()) : 1.;
  const double duration = seq->GetDuration() / frequency;
  if (!isfinite(duration) || duration < 0 || duration > 86400)
    throw runtime_error("Invalid clip duration");
  j.StartObject();
  j.Key("name");
  j.String(seq->GetName().c_str());
  j.Key("duration");
  j.Double(duration);
  j.Key("tracks");
  j.StartArray();
  for (unsigned i = 0; i < seq->GetNumEvaluators(); ++i) {
    auto *ev = seq->GetEvaluatorAt(i);
    if (!ev || !ev->GetCtlrType().Exists() || !ev->GetAVObjectName().Exists())
      continue;
    string type = ev->GetCtlrType().c_str();
    if (type != "NiTextureTransformController" && type != "NiVisController" &&
        type != "NiMaterialColorController" && type != "NiAlphaController")
      continue;
    auto channel = ev->GetRawEvalPBChannelType(0);
    int width = channel == PBPOINT3CHANNEL  ? 3
                : channel == PBCOLORCHANNEL ? 4
                                            : 1;
    if (width == 1 && channel != PBBOOLCHANNEL && channel != PBFLOATCHANNEL)
      continue;
    NiScratchPad scratch(ev);
    auto *data = static_cast<NiEvaluatorSPData *>(
        scratch.GetDataBlock(SPBEVALUATORSPDATA));
    bool posed = ev->IsRawEvalChannelPosed(0);
    if (!posed && (!scratch.GetNumBlockItems(SPBEVALUATORSPDATA) || !data))
      continue;
    j.StartObject();
    j.Key("target");
    j.String(ev->GetAVObjectName().c_str());
    j.Key("type");
    j.String(type.c_str());
    j.Key("id");
    j.String(ev->GetCtlrID().Exists() ? ev->GetCtlrID().c_str() : "");
    j.Key("keys");
    j.StartArray();
    int last = posed ? 0 : static_cast<int>(ceil(duration * 30));
    for (int k = 0; k <= last; ++k) {
      double seconds = min(k / 30., duration);
      float value[4] = {};
      if (!(posed ? ev->GetChannelPosedValue(0, value)
                  : ev->UpdateChannel(static_cast<float>(seconds * frequency),
                                      0, data, value)))
        continue;
      j.StartArray();
      j.Double(seconds);
      for (int c = 0; c < width; ++c)
        j.Double(value[c]);
      j.EndArray();
    }
    j.EndArray();
    j.EndObject();
  }
  j.EndArray();
  j.EndObject();
}

// NIF-only scenes can put interpolators directly on nodes or their render
// properties.
void writeAttachedEffects(Json &j, const NodeIndexMap &nodes) {
  struct Track {
    string name;
    NiInterpController *controller;
    NiInterpolator *interpolator;
  };
  vector<Track> tracks;
  double duration = 0;
  for (auto &[node, index] : nodes) {
    vector<NiObjectNET *> owners{node};
    auto &props = node->GetPropertyList();
    for (auto it = props.GetHeadPos(); it;)
      owners.push_back(props.GetNext(it));
    for (auto *owner : owners) {
      for (auto *ctl = owner->GetControllers(); ctl; ctl = ctl->GetNext()) {
        auto *ctrl = NiDynamicCast(NiInterpController, ctl);
        if (!ctrl || !ctrl->GetInterpolatorCount())
          continue;
        string type = ctrl->GetRTTI()->GetName();
        if (type != "NiAlphaController" && type != "NiVisController" &&
            type != "NiTextureTransformController" &&
            type != "NiMaterialColorController")
          continue;
        auto *interp = ctrl->GetInterpolator();
        if (!interp)
          continue;
        float begin, end;
        interp->GetActiveTimeRange(begin, end);
        double frequency = abs(ctrl->GetFrequency());
        double length = frequency > 0 ? (end - begin) / frequency : 0;
        if (!isfinite(length) || length < 0 || length > 86400)
          continue;
        duration = max(duration, length);
        tracks.push_back({GetExportNodeName(node), ctrl, interp});
      }
    }
  }
  if (tracks.empty())
    return;
  j.StartObject();
  j.Key("name");
  j.String("NifAnimation");
  j.Key("duration");
  j.Double(duration);
  j.Key("tracks");
  j.StartArray();
  for (const auto &t : tracks) {
    auto *ctl = t.controller;
    auto *interp = t.interpolator;
    j.StartObject();
    j.Key("target");
    j.String(t.name.c_str());
    j.Key("type");
    j.String(ctl->GetRTTI()->GetName());
    j.Key("id");
    const char *id = ctl->GetCtlrID();
    j.String(id ? id : "");
    j.Key("keys");
    j.StartArray();
    ctl->Start(0.f);
    for (unsigned i = 0; i <= ceil(duration * 30); ++i) {
      double sec = min(i / 30., duration);
      float local = ctl->ComputeScaledTime(static_cast<float>(sec));
      NiPoint3 rgb;
      bool visible;
      float scalar;
      float values[3];
      unsigned width = 1;
      if (interp->IsPoint3ValueSupported() &&
          interp->Update(local, ctl->GetTarget(), rgb)) {
        width = 3;
        values[0] = rgb.x;
        values[1] = rgb.y;
        values[2] = rgb.z;
      } else if (interp->IsBoolValueSupported() &&
                 interp->Update(local, ctl->GetTarget(), visible))
        values[0] = visible ? 1.f : 0.f;
      else if (interp->IsFloatValueSupported() &&
               interp->Update(local, ctl->GetTarget(), scalar))
        values[0] = scalar;
      else
        continue;
      j.StartArray();
      j.Double(sec);
      for (unsigned n = 0; n < width; ++n)
        j.Double(values[n]);
      j.EndArray();
    }
    j.EndArray();
    j.EndObject();
  }
  j.EndArray();
  j.EndObject();
}
