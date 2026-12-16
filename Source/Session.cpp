#include "Session.h"
#include "Params.h"

namespace
{
    const char* const kPresetExt = ".bmpreset";
}

BMSession::BMSession(juce::AudioProcessorValueTreeState& state) : apvts(state)
{
    buildFactory();
    rebase();
    slots[0] = stable;
    presetSnapshot = capture(true);
}

bool BMSession::isListeningAid(const juce::String& id)
{
    return id == BMParamIDs::bypass || id == BMParamIDs::match || id == BMParamIDs::monitor;
}

BMSession::Snapshot BMSession::capture(bool forPreset) const
{
    Snapshot s;
    for (auto* p : apvts.processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p))
        {
            const auto id = r->getParameterID();
            if (isListeningAid(id) || (forPreset && id == BMParamIDs::inputGain)) continue;
            s[id] = r->convertFrom0to1(r->getValue());
        }
    return s;
}

void BMSession::apply(const Snapshot& s, bool forPreset)
{
    for (const auto& [id, v] : s)
    {
        if (isListeningAid(id) || (forPreset && id == BMParamIDs::inputGain)) continue;
        if (auto* r = apvts.getParameter(id))
        {
            const float norm = r->convertTo0to1(v);
            if (std::abs(norm - r->getValue()) < 1.0e-6f) continue;
            r->beginChangeGesture();
            r->setValueNotifyingHost(norm);
            r->endChangeGesture();
        }
    }
}

bool BMSession::same(const Snapshot& a, const Snapshot& b)
{
    if (a.size() != b.size()) return false;
    for (const auto& [id, v] : a)
    {
        const auto it = b.find(id);
        if (it == b.end() || std::abs(it->second - v) > 1.0e-4f) return false;
    }
    return true;
}

juce::String BMSession::toString(const Snapshot& s)
{
    juce::StringArray parts;
    for (const auto& [id, v] : s) parts.add(id + "=" + juce::String(v, 5));
    return parts.joinIntoString(";");
}

BMSession::Snapshot BMSession::fromString(const juce::String& text)
{
    Snapshot s;
    for (const auto& part : juce::StringArray::fromTokens(text, ";", ""))
        if (part.contains("="))
            s[part.upToFirstOccurrenceOf("=", false, false)] = part.fromFirstOccurrenceOf("=", false, false).getFloatValue();
    return s;
}

void BMSession::rebase()
{
    stable = capture();
    pending = stable;
    pendingTicks = 0;
}

void BMSession::tick()
{
    const auto cur = capture();
    if (! same(cur, pending))
    {
        pending = cur;
        pendingTicks = 0;
        return;
    }
    if (! same(pending, stable) && ++pendingTicks >= kStableTicks)
    {
        undoStack.push_back(stable);
        if (undoStack.size() > kMaxUndo) undoStack.erase(undoStack.begin());
        redoStack.clear();
        stable = pending;
    }
}

void BMSession::clearHistory()
{
    undoStack.clear();
    redoStack.clear();
    rebase();
    slot = 0;
    slots[0] = stable;
    slots[1].clear();
}

// ----------------------------------------------------------------- Undo / Redo
void BMSession::undo()
{
    const auto cur = capture();
    if (! same(cur, stable))
    {
        // Un réglage en cours (pas encore stabilisé) compte comme une étape.
        undoStack.push_back(stable);
        stable = cur;
    }
    if (undoStack.empty()) return;
    redoStack.push_back(stable);
    stable = undoStack.back();
    undoStack.pop_back();
    apply(stable);
    pending = stable;
    pendingTicks = 0;
}

void BMSession::redo()
{
    if (redoStack.empty()) return;
    undoStack.push_back(capture());
    stable = redoStack.back();
    redoStack.pop_back();
    apply(stable);
    pending = stable;
    pendingTicks = 0;
}

// ----------------------------------------------------------------- A/B
void BMSession::selectSlot(int newSlot)
{
    newSlot = juce::jlimit(0, 1, newSlot);
    if (newSlot == slot) return;
    slots[static_cast<size_t>(slot)] = capture();
    slot = newSlot;
    auto& target = slots[static_cast<size_t>(slot)];
    if (target.empty()) target = slots[static_cast<size_t>(1 - slot)];   // 1re visite : copie de l'autre
    apply(target);
}

void BMSession::copyToOther()
{
    slots[static_cast<size_t>(1 - slot)] = capture();
}

// ----------------------------------------------------------------- Défaut
juce::File BMSession::getUserFolder()
{
    return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(JucePlugin_Name);
}

bool BMSession::saveAsDefault()
{
    return writePresetFile(getDefaultFile(), capture(), "Default");
}

bool BMSession::loadDefault()
{
    Snapshot s;
    juce::String name;
    if (! readPresetFile(getDefaultFile(), s, name)) return false;
    apply(s);
    presetName = "Défaut"_u;
    presetSnapshot = capture(true);
    return true;
}

void BMSession::resetToFactory()
{
    Snapshot s;
    for (auto* p : apvts.processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p))
            s[r->getParameterID()] = r->convertFrom0to1(r->getDefaultValue());
    apply(s);
    presetName = "Neutre";
    presetSnapshot = capture(true);
}

// ----------------------------------------------------------------- Presets
bool BMSession::writePresetFile(const juce::File& f, const Snapshot& s, const juce::String& name) const
{
    juce::XmlElement xml("BigMasterPreset");
    xml.setAttribute("name", name);
    xml.setAttribute("version", 1);
    for (const auto& [id, v] : s)
    {
        auto* e = xml.createNewChildElement("PARAM");
        e->setAttribute("id", id);
        e->setAttribute("value", static_cast<double>(v));
    }
    if (! f.getParentDirectory().createDirectory()) return false;
    return xml.writeTo(f);
}

bool BMSession::readPresetFile(const juce::File& f, Snapshot& s, juce::String& name) const
{
    if (! f.existsAsFile()) return false;
    const auto xml = juce::XmlDocument::parse(f);
    if (xml == nullptr || ! xml->hasTagName("BigMasterPreset")) return false;
    name = xml->getStringAttribute("name", f.getFileNameWithoutExtension());
    s.clear();
    for (auto* e : xml->getChildWithTagNameIterator("PARAM"))
        s[e->getStringAttribute("id")] = static_cast<float>(e->getDoubleAttribute("value"));
    return true;
}

juce::Array<juce::File> BMSession::getUserPresetFiles() const
{
    auto files = getPresetsFolder().findChildFiles(juce::File::findFiles, false, juce::String("*") + kPresetExt);
    files.sort();
    return files;
}

void BMSession::loadFactoryPreset(int index)
{
    if (index < 0 || index >= static_cast<int>(factory.size())) return;
    // Valeurs d'usine pour tout ce que le preset ne précise pas
    Snapshot s;
    for (auto* p : apvts.processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p))
            s[r->getParameterID()] = r->convertFrom0to1(r->getDefaultValue());
    for (const auto& [id, v] : factory[static_cast<size_t>(index)].values) s[id] = v;
    apply(s, true);
    presetName = factory[static_cast<size_t>(index)].name;
    presetSnapshot = capture(true);
}

bool BMSession::loadUserPreset(const juce::File& f)
{
    Snapshot fileValues;
    juce::String name;
    if (! readPresetFile(f, fileValues, name)) return false;
    Snapshot s;
    for (auto* p : apvts.processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p))
            s[r->getParameterID()] = r->convertFrom0to1(r->getDefaultValue());
    for (const auto& [id, v] : fileValues) s[id] = v;
    apply(s, true);
    presetName = f.getFileNameWithoutExtension();
    presetSnapshot = capture(true);
    return true;
}

bool BMSession::saveUserPreset(const juce::String& rawName)
{
    const auto name = juce::File::createLegalFileName(rawName.trim());
    if (name.isEmpty()) return false;
    return savePresetTo(getPresetsFolder().getChildFile(name + kPresetExt), name);
}

bool BMSession::savePresetTo(const juce::File& f, const juce::String& name)
{
    if (! writePresetFile(f, capture(true), name)) return false;
    presetName = name;
    presetSnapshot = capture(true);
    return true;
}

void BMSession::stepPreset(int delta)
{
    const auto user = getUserPresetFiles();
    const int nf = static_cast<int>(factory.size());
    const int total = nf + user.size();
    if (total == 0) return;
    int cur = -1;
    for (int i = 0; i < nf; ++i) if (factory[static_cast<size_t>(i)].name == presetName) cur = i;
    for (int i = 0; i < user.size(); ++i) if (user[i].getFileNameWithoutExtension() == presetName) cur = nf + i;
    const int next = cur < 0 ? (delta > 0 ? 0 : total - 1) : (cur + delta + total) % total;
    if (next < nf) loadFactoryPreset(next);
    else loadUserPreset(user[next - nf]);
}

bool BMSession::isModified() const
{
    return ! same(capture(true), presetSnapshot);
}

// ----------------------------------------------------------------- Session DAW
void BMSession::writeTo(juce::ValueTree& state) const
{
    auto cur = slots;
    cur[static_cast<size_t>(slot)] = capture();
    state.setProperty("bmSlot", slot, nullptr);
    state.setProperty("bmSlotA", toString(cur[0]), nullptr);
    state.setProperty("bmSlotB", toString(cur[1]), nullptr);
    state.setProperty("bmPreset", presetName, nullptr);
    state.setProperty("bmPresetRef", toString(presetSnapshot), nullptr);
}

void BMSession::readFrom(const juce::ValueTree& state)
{
    slot = juce::jlimit(0, 1, static_cast<int>(state.getProperty("bmSlot", 0)));
    slots[0] = fromString(state.getProperty("bmSlotA", "").toString());
    slots[1] = fromString(state.getProperty("bmSlotB", "").toString());
    presetName = state.getProperty("bmPreset", "Neutre").toString();
    const auto ref = state.getProperty("bmPresetRef", "").toString();
    presetSnapshot = ref.isNotEmpty() ? fromString(ref) : capture(true);
    undoStack.clear();
    redoStack.clear();
    rebase();
}

// ----------------------------------------------------------------- Presets d'usine
void BMSession::buildFactory()
{
    namespace ID = BMParamIDs;
    // Modèles ANALOG : 0 WARM, 1 BASS, 2 PUNCH, 3 ADAPT. Low Cut : 3 = 24 Hz, 4 = 30 Hz. High Cut : 3 = 12,5 kHz.
    factory = {
        { "Neutre", "Base", {} },

        { "Trap fort", "Rap / Trap",
          { { ID::spectralAmt, 60 }, { ID::glue, 45 }, { ID::detail, 50 }, { ID::color, 40 }, { ID::analogModel, 3 },
            { ID::width, 55 }, { ID::bass, 1.5f }, { ID::air, 2 }, { ID::clipGain, 4 }, { ID::limGain, 4 } } },
        { "Rap voix devant", "Rap / Trap",
          { { ID::spectralAmt, 50 }, { ID::glue, 35 }, { ID::detail, 60 }, { ID::color, 30 }, { ID::analogModel, 0 },
            { ID::width, 52 }, { ID::bass, 0.5f }, { ID::air, 2.5f }, { ID::clipGain, 2 }, { ID::limGain, 3 } } },
        { "Drill sombre", "Rap / Trap",
          { { ID::spectralAmt, 45 }, { ID::glue, 50 }, { ID::detail, 40 }, { ID::color, 55 }, { ID::analogModel, 1 },
            { ID::lowCut, 3 }, { ID::bass, 2.5f }, { ID::clipGain, 5 }, { ID::limGain, 3 } } },

        { "Pop brillant", "Pop / Électro"_u,
          { { ID::spectralAmt, 55 }, { ID::glue, 40 }, { ID::detail, 40 }, { ID::color, 25 }, { ID::analogModel, 2 },
            { ID::width, 58 }, { ID::bass, 1 }, { ID::air, 3.5f }, { ID::clipGain, 2 }, { ID::limGain, 4 }, { ID::limClean, 1 } } },
        { "Électro club"_u, "Pop / Électro"_u,
          { { ID::spectralAmt, 50 }, { ID::glue, 55 }, { ID::detail, 30 }, { ID::color, 45 }, { ID::analogModel, 2 },
            { ID::width, 60 }, { ID::bass, 2 }, { ID::air, 2 }, { ID::clipGain, 5 }, { ID::limGain, 5 } } },

        { "Rock / Métal dense"_u, "Rock",
          { { ID::spectralAmt, 70 }, { ID::glue, 60 }, { ID::detail, 35 }, { ID::color, 50 }, { ID::analogModel, 0 },
            { ID::lowCut, 4 }, { ID::width, 56 }, { ID::bass, 1 }, { ID::air, 1.5f }, { ID::clipGain, 4 }, { ID::limGain, 4 } } },

        { "Acoustique naturel", "Doux",
          { { ID::spectralAmt, 35 }, { ID::glue, 25 }, { ID::detail, 50 }, { ID::color, 15 }, { ID::analogModel, 0 },
            { ID::width, 52 }, { ID::air, 1.5f }, { ID::limGain, 2 }, { ID::limClean, 1 }, { ID::limTP, 1 } } },
        { "Lo-fi chaud", "Doux",
          { { ID::spectralAmt, 20 }, { ID::glue, 40 }, { ID::detail, 20 }, { ID::color, 70 }, { ID::analogModel, 1 },
            { ID::highCut, 3 }, { ID::width, 45 }, { ID::bass, 2 }, { ID::air, -2 }, { ID::clipGain, 3 }, { ID::limGain, 2 } } },

        { "Mixbus glue léger"_u, "Outils",
          { { ID::spectralAmt, 30 }, { ID::glue, 30 }, { ID::color, 20 }, { ID::clipOn, 0 }, { ID::limOn, 0 } } },
        { "Streaming -14 LUFS", "Outils",
          { { ID::spectralAmt, 40 }, { ID::glue, 35 }, { ID::detail, 40 }, { ID::color, 25 },
            { ID::limGain, 2 }, { ID::limClean, 1 }, { ID::limTP, 1 } } },
    };
}
