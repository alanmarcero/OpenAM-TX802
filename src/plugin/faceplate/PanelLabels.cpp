#include "PanelLabels.h"

namespace tx802::faceplate {
namespace {

struct Lines {
    const char* primary;
    const char* secondary;
    const char* tertiary;
};

Lines linesFor(PanelKey key) {
    switch (key) {
        case PanelKey::Key0: return { "0", "ABC", "" };
        case PanelKey::Key1: return { "1", "DEF", "" };
        case PanelKey::Key2: return { "2", "GHI", "" };
        case PanelKey::Key3: return { "3", "JKL", "" };
        case PanelKey::Key4: return { "4", "MNO", "" };
        case PanelKey::Key5: return { "5", "PQR", "" };
        case PanelKey::Key6: return { "6", "STU", "" };
        case PanelKey::Key7: return { "7", "VWX", "" };
        case PanelKey::Key8: return { "8", "YZ!", "" };
        case PanelKey::Key9: return { "9", "&+/", "" };
        case PanelKey::CursorLeft: return { "INT", "<-", "" };
        case PanelKey::CursorRight: return { "CRT", "->", "" };
        case PanelKey::Enter: return { "ENTER", "", "" };
        case PanelKey::NoDec: return { "-1", "OFF/NO", "LOWERCASE" };
        case PanelKey::YesInc: return { "+1", "ON/YES", "UPPERCASE" };
        case PanelKey::Minus: return { "-", "/.'", "" };
        case PanelKey::PerfSelect: return { "PERFORM SELECT", "", "" };
        case PanelKey::VoiceSelect: return { "VOICE SELECT", "", "" };
        case PanelKey::SystemSetup: return { "SYSTEM SETUP", "", "" };
        case PanelKey::Utility: return { "UTILITY", "", "" };
        case PanelKey::PerfEdit: return { "PERFORM EDIT", "", "" };
        case PanelKey::VoiceEdit1: return { "VOICE EDIT (I)", "", "" };
        case PanelKey::VoiceEdit2: return { "VOICE EDIT (II)", "", "" };
        case PanelKey::Store: return { "STORE/COMPARE", "", "" };
        case PanelKey::TG1: return { "1", "", "" };
        case PanelKey::TG2: return { "2", "", "" };
        case PanelKey::TG3: return { "3", "", "" };
        case PanelKey::TG4: return { "4", "", "" };
        case PanelKey::TG5: return { "5", "", "" };
        case PanelKey::TG6: return { "6", "", "" };
        case PanelKey::TG7: return { "7", "", "" };
        case PanelKey::TG8: return { "8", "", "" };
        case PanelKey::Count: break;
    }
    return { "", "", "" };
}

juce::String expect(PanelKey key, const char* p, const char* s, const char* t) {
    if (primary(key) != p || secondary(key) != s || tertiary(key) != t)
        return juce::String("label ") + p;
    return {};
}

} // namespace

juce::String primary(PanelKey key) { return linesFor(key).primary; }
juce::String secondary(PanelKey key) { return linesFor(key).secondary; }
juce::String tertiary(PanelKey key) { return linesFor(key).tertiary; }

juce::String silkText(SilkId id) {
    switch (id) {
        case SilkId::Brand: return "OPENAM";
        case SilkId::Model: return "TX802";
        case SilkId::Subtitle: return "FM TONE GENERATOR";
        case SilkId::PowerLabel: return "POWER";
        case SilkId::PhonesLabel: return "PHONES";
        case SilkId::TgLabel: return "TONE GENERATOR ON/OFF / PARAMETER SELECT";
        case SilkId::ModeLabel: return "MODE SELECT";
        case SilkId::CartridgeLabel: return "CARTRIDGE";
        case SilkId::DataLabel: return "DATA ENTRY";
        case SilkId::AssignLabel: return "ASSIGN";
        default: return {};
    }
}

juce::String validateLabels() {
    if (auto e = expect(PanelKey::PerfSelect, "PERFORM SELECT", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::VoiceSelect, "VOICE SELECT", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::SystemSetup, "SYSTEM SETUP", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Utility, "UTILITY", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::PerfEdit, "PERFORM EDIT", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::VoiceEdit1, "VOICE EDIT (I)", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::VoiceEdit2, "VOICE EDIT (II)", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Store, "STORE/COMPARE", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key0, "0", "ABC", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key1, "1", "DEF", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key2, "2", "GHI", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key3, "3", "JKL", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key4, "4", "MNO", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key5, "5", "PQR", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key6, "6", "STU", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key7, "7", "VWX", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key8, "8", "YZ!", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Key9, "9", "&+/", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::CursorLeft, "INT", "<-", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::CursorRight, "CRT", "->", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Enter, "ENTER", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::NoDec, "-1", "OFF/NO", "LOWERCASE"); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::YesInc, "+1", "ON/YES", "UPPERCASE"); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::Minus, "-", "/.'", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::TG1, "1", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::TG2, "2", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::TG3, "3", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::TG4, "4", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::TG5, "5", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::TG6, "6", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::TG7, "7", "", ""); e.isNotEmpty()) return e;
    if (auto e = expect(PanelKey::TG8, "8", "", ""); e.isNotEmpty()) return e;
    if (primary(PanelKey::PerfSelect) == "PERF")
        return "PERF is not the factory key top";
    if (silkText(SilkId::Model) != "TX802")
        return "model silk";
    if (silkText(SilkId::Brand) != "OPENAM")
        return "brand silk";
    if (silkText(SilkId::AssignLabel) != "ASSIGN")
        return "assign silk";
    return {};
}

} // namespace tx802::faceplate
