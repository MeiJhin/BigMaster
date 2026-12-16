#pragma once

// ---------------------------------------------------------------------------
// Gestion des réglages (thread message uniquement, jamais dans l'audio) :
//  - A/B et A→B : deux mémoires de réglages, la courante est éditée en direct.
//  - Undo/Redo : instantanés pris quand les réglages se stabilisent (≈ 0,4 s
//    sans mouvement) → un geste de bouton = une étape d'annulation.
//  - Réglage par défaut : Documents/Big Master/Default.bmpreset.
//  - Presets : usine (dans le code) + utilisateur (Documents/Big Master/Presets).
// Bypass, Match et Monitor sont des aides d'écoute : jamais dans A/B, Undo,
// presets ou défaut. Les presets ne touchent pas non plus au gain d'entrée
// (il dépend du niveau du mix).
// ---------------------------------------------------------------------------

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <map>
#include <vector>

class BMSession
{
public:
    using Snapshot = std::map<juce::String, float>;   // ID → valeur réelle

    struct FactoryPreset
    {
        juce::String name, category;
        Snapshot values;   // seulement les paramètres qui changent par rapport aux valeurs d'usine
    };

    explicit BMSession(juce::AudioProcessorValueTreeState& state);

    // À appeler régulièrement (timer 20 Hz du processeur).
    void tick();

    // --- A/B ---
    int  getSlot() const noexcept { return slot; }
    void selectSlot(int newSlot);
    void copyToOther();                 // A→B (ou B→A si on est sur B)

    // --- Undo / Redo ---
    bool canUndo() const noexcept { return ! undoStack.empty(); }
    bool canRedo() const noexcept { return ! redoStack.empty(); }
    void undo();
    void redo();

    // --- Réglage par défaut ---
    static juce::File getUserFolder();
    static juce::File getDefaultFile() { return getUserFolder().getChildFile("Default.bmpreset"); }
    bool saveAsDefault();
    bool loadDefault();                 // false si aucun défaut enregistré
    void resetToFactory();

    // --- Presets ---
    static juce::File getPresetsFolder() { return getUserFolder().getChildFile("Presets"); }
    const std::vector<FactoryPreset>& getFactoryPresets() const noexcept { return factory; }
    juce::Array<juce::File> getUserPresetFiles() const;
    void loadFactoryPreset(int index);
    bool loadUserPreset(const juce::File& f);
    bool saveUserPreset(const juce::String& name);
    bool savePresetTo(const juce::File& f, const juce::String& name);   // fichier quelconque (tests, export)
    void stepPreset(int delta);         // parcourt usine puis utilisateur
    juce::String getPresetName() const { return presetName; }
    bool isModified() const;            // réglages changés depuis le chargement du preset

    // Oublie l'historique : l'état actuel devient le point de départ (A = état actuel, B vide).
    void clearHistory();

    // --- Sauvegarde dans la session du DAW ---
    void writeTo(juce::ValueTree& state) const;
    void readFrom(const juce::ValueTree& state);

    // Outils
    Snapshot capture(bool forPreset = false) const;
    void apply(const Snapshot& s, bool forPreset = false);
    static juce::String toString(const Snapshot& s);
    static Snapshot fromString(const juce::String& text);
    static bool isListeningAid(const juce::String& id);

private:
    void buildFactory();
    void rebase();                      // l'état actuel devient la référence (pas d'étape d'undo)
    static bool same(const Snapshot& a, const Snapshot& b);
    bool writePresetFile(const juce::File& f, const Snapshot& s, const juce::String& name) const;
    bool readPresetFile(const juce::File& f, Snapshot& s, juce::String& name) const;

    juce::AudioProcessorValueTreeState& apvts;
    std::vector<FactoryPreset> factory;

    std::array<Snapshot, 2> slots;
    int slot = 0;

    std::vector<Snapshot> undoStack, redoStack;
    Snapshot stable, pending;
    int pendingTicks = 0;
    static constexpr int kStableTicks = 8;      // 8 × 50 ms = 0,4 s
    static constexpr size_t kMaxUndo = 64;

    juce::String presetName { "Neutre" };
    Snapshot presetSnapshot;
};
