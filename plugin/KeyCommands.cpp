#include "KeyCommands.h"
#include "Edition.h"
#include "PluginProcessor.h"

namespace keycmd {

// The table. Ids are stable (saved in settings and XML files): add new ones, never rename.
// "command + X" means Ctrl+X on Windows / Linux and Cmd+X on a Mac.
const std::vector<Command>& commands() {
  static const std::vector<Command> list = {
    { "transport.play",          "Play / stop the sampler",            "Transport", "spacebar" },
    { "transport.stop",          "Stop the sampler",                   "Transport", "shift + spacebar" },
    { "transport.record",        "Record into the sampler (REC)",      "Transport", "R" },
    { "transport.resample",      "Rolling resampler on / stop",        "Transport", "shift + R" },
    { "transport.resamplePause", "Pause / resume the resampler",       "Transport", "" },

    { "edit.undo",               "Undo",                               "Edit",      "command + Z" },
    { "edit.redo",               "Redo",                               "Edit",      "command + Y;command + shift + Z" },

    { "view.sampler",            "Show the sampler page",              "View",      "S" },
    { "view.erosion",            "Show Erosion",                       "View",      "1" },
    { "view.magma",              "Show Magma",                         "View",      "2" },
    { "view.morphic",            "Show Morphic",                       "View",      "3" },
    { "view.plangent",           "Show Plangent",                      "View",      "4" },
    { "view.sediment",           "Show Sediment",                      "View",      "5" },
    { "view.modulation",         "Show / hide Modulation",             "View",      "M" },
    { "view.settings",           "Open the Settings menu",             "View",      "" },
    { "view.myCommands",         "Open My commands",                   "View",      "command + K" },

    { "module.erosion.power",    "Erosion on / off",                   "Modules",   "shift + 1" },
    { "module.magma.power",      "Magma on / off",                     "Modules",   "shift + 2" },
    { "module.morphic.power",    "Morphic on / off",                   "Modules",   "shift + 3" },
    { "module.plangent.power",   "Plangent on / off",                  "Modules",   "shift + 4" },
    { "module.sediment.power",   "Sediment on / off",                  "Modules",   "shift + 5" },
    { "module.defaultOrder",     "Put the modules in the default order", "Modules", "" },

    { "sampler.load",            "Load sample...",                     "Sampler",   "command + O" },
    { "sampler.remove",          "Remove the sample",                  "Sampler",   "" },
    { "sampler.sliceHits",       "Slice at hitpoints",                 "Sampler",   "H" },
    { "sampler.sliceGrid",       "Slice on the grid (quantize)",       "Sampler",   "G" },
    { "sampler.clearSlices",     "Clear slices",                       "Sampler",   "" },
    { "sampler.removeSilences",  "Remove silences",                    "Sampler",   "" },
    { "sampler.normalize",       "Normalize on / off",                 "Sampler",   "N" },
    { "sampler.selectAll",       "Select all slices",                  "Sampler",   "command + A" },
    { "sampler.selectNone",      "Select none",                        "Sampler",   "escape" },
    { "sampler.shuffle",         "Shuffle slices",                     "Sampler",   "X" },
    { "sampler.resetOrder",      "Reset slice order",                  "Sampler",   "" },
    { "sampler.reverse",         "Reverse slices",                     "Sampler",   "V" },
    { "sampler.retrigger",       "Retrigger lanes on / off",           "Sampler",   "L" },
    { "sampler.clearEdits",      "Clear slice edits",                  "Sampler",   "command + backspace" },
    { "sampler.randomPitch",     "Randomize pitch",                    "Sampler",   "P" },
    { "sampler.evolve",          "Evolve on / off",                    "Sampler",   "E" },
    { "sampler.tap",             "Tap tempo",                          "Sampler",   "T" },
    { "sampler.zoomIn",          "Zoom in on the waveform",            "Sampler",   "=;numpad +" },
    { "sampler.zoomOut",         "Zoom out",                           "Sampler",   "-;numpad -" },
    { "sampler.zoomAll",         "Show the whole loop",                "Sampler",   "0" },

    { "app.audioSettings",       "Audio / MIDI settings...",           "Standalone", "command + ," },
    { "app.saveState",           "Save current state...",              "Standalone", "command + S" },
    { "app.loadState",           "Load a saved state...",              "Standalone", "command + L" },
    { "app.resetState",          "Reset to default state",             "Standalone", "" },
  };
  return list;
}

const Command* find(const juce::String& id) {
  for (auto& c : commands())
    if (id == c.id) return &c;
  return nullptr;
}

bool availableHere(const Command& c, bool standalone) {
  const juce::String cat(c.category), id(c.id);
  if (cat == "Standalone") return standalone;
  if (edition::kCore && (cat == "Sampler" || id.startsWith("transport.") || id == "view.sampler")) return false;
  return true;
}

juce::String prettyKey(const juce::KeyPress& k) {
  const auto m = k.getModifiers();
  juce::StringArray out;
  if (m.isCtrlDown()) out.add("Ctrl");
  if (m.isShiftDown()) out.add("Shift");
#if JUCE_MAC
  if (m.isAltDown()) out.add("Option");
  if (m.isCommandDown()) out.add("Cmd");
#else
  if (m.isAltDown()) out.add("Alt");
#endif
  juce::String p = juce::KeyPress(k.getKeyCode()).getTextDescription();  // the key alone
  if (p == "spacebar") p = "Space";
  else if (p == "escape") p = "Esc";
  else if (p.startsWith("cursor ")) p = p.fromFirstOccurrenceOf("cursor ", false, false) + " arrow";
  else if (p.startsWith("numpad")) p = "Num " + p.fromFirstOccurrenceOf("numpad", false, false).trim();
  out.add(p.substring(0, 1).toUpperCase() + p.substring(1));
  return out.joinIntoString("+");
}

juce::String prettyKeys(const juce::Array<juce::KeyPress>& keys) {
  juce::StringArray s;
  for (auto& k : keys) s.add(prettyKey(k));
  return s.joinIntoString(",  ");
}

juce::String keysToText(const juce::Array<juce::KeyPress>& keys) {
  juce::StringArray s;
  for (auto& k : keys) s.add(k.getTextDescription());
  return s.joinIntoString(";");
}

juce::Array<juce::KeyPress> keysFromText(const juce::String& text) {
  juce::Array<juce::KeyPress> out;
  for (auto& t : juce::StringArray::fromTokens(text, ";", "")) {
    if (t.trim().isEmpty()) continue;
    auto k = juce::KeyPress::createFromDescription(t.trim());
    if (k.isValid() && !out.contains(k)) out.add(k);
  }
  return out;
}

bool matches(const Command& c, const juce::Array<juce::KeyPress>& keys, const juce::String& query) {
  const juce::String hay = (juce::String(c.name) + " " + c.category + " " + c.id + " " + prettyKeys(keys) + " " +
                            keysToText(keys)).toLowerCase();
  for (auto& w : juce::StringArray::fromTokens(query.toLowerCase(), " ", "\""))
    if (w.isNotEmpty() && !hay.contains(w)) return false;
  return true;
}

// ---- KeyMap -------------------------------------------------------------------

void KeyMap::resetToDefaults() {
  keys.clear();
  for (auto& c : commands()) keys[c.id] = keysFromText(c.defaultKeys);
}

const juce::Array<juce::KeyPress>& KeyMap::keysFor(const juce::String& id) const {
  static const juce::Array<juce::KeyPress> none;
  auto it = keys.find(id);
  return it == keys.end() ? none : it->second;
}

void KeyMap::setKeys(const juce::String& id, const juce::Array<juce::KeyPress>& k) {
  if (find(id) != nullptr) keys[id] = k;
}

juce::String KeyMap::commandFor(const juce::KeyPress& k, const std::function<bool(const Command&)>& usable) const {
  for (auto& c : commands()) {
    if (usable && !usable(c)) continue;
    for (auto& mine : keysFor(c.id))
      if (mine == k) return c.id;
  }
  return {};
}

std::unique_ptr<juce::XmlElement> KeyMap::toXml() const {
  auto root = std::make_unique<juce::XmlElement>("KeyCommands");
  root->setAttribute("app", kAppName);
  root->setAttribute("version", 1);
  for (auto& c : commands()) {
    auto* e = root->createNewChildElement("Command");
    e->setAttribute("id", c.id);
    e->setAttribute("keys", keysToText(keysFor(c.id)));
  }
  return root;
}

bool KeyMap::fromXml(const juce::XmlElement& xml, juce::String& error) {
  if (!xml.hasTagName("KeyCommands")) { error = "This isn't a key command file."; return false; }
  const juce::String app = xml.getStringAttribute("app");
  int known = 0, unknown = 0;
  for (auto* e : xml.getChildWithTagNameIterator("Command"))
    (find(e->getStringAttribute("id")) != nullptr ? known : unknown)++;
  if (app != kAppName && (known == 0 || unknown > 0)) {
    error = "This file is for " + (app.isEmpty() ? juce::String("another app") : app) +
            ", and its commands don't match Recursive's.";
    return false;
  }
  if (known == 0) { error = "The file has no commands Recursive knows."; return false; }
  resetToDefaults();  // commands missing from the file keep their default keys
  for (auto* e : xml.getChildWithTagNameIterator("Command")) {
    const juce::String id = e->getStringAttribute("id");
    if (find(id) != nullptr && e->hasAttribute("keys")) keys[id] = keysFromText(e->getStringAttribute("keys"));
  }
  return true;
}

bool KeyMap::exportTo(const juce::File& f) const {
  return toXml()->writeTo(f);
}

bool KeyMap::importFrom(const juce::File& f, juce::String& error) {
  auto xml = juce::XmlDocument::parse(f);
  if (xml == nullptr) { error = "Couldn't read " + f.getFileName() + " (not an XML file?)."; return false; }
  KeyMap tmp;
  if (!tmp.fromXml(*xml, error)) return false;
  *this = tmp;
  return true;
}

// ---- The user's map -----------------------------------------------------------

static bool persist = true;
static constexpr const char* kSettingsKey = "keyCommands";

void setPersistence(bool on) { persist = on; }

KeyMap& userMap() {
  static KeyMap map = [] {
    KeyMap m;
    if (persist) {
      if (auto xml = juce::parseXML(GrimoireProcessor::appSettings().getValue(kSettingsKey))) {
        juce::String err;
        m.fromXml(*xml, err);  // a broken entry just leaves the defaults
      }
    }
    return m;
  }();
  return map;
}

void save() {
  if (!persist) return;
  auto& s = GrimoireProcessor::appSettings();
  s.setValue(kSettingsKey, userMap().toXml()->toString(juce::XmlElement::TextFormat().singleLine()));
  s.saveIfNeeded();
}

}  // namespace keycmd
