// Key commands ("My commands"): one table of everything a key can do, the user's
// key assignments (saved in the app's settings file, for every project), and the
// shared XML backup format (the same as Sourceweaver's):
//   <KeyCommands app="Recursive" version="1">
//     <Command id="transport.play" keys="spacebar"/>   (keys: ';'-separated KeyPress descriptions, "" = none)
//   </KeyCommands>
// Command ids are stable: never rename or remove one once shipped (only add).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace keycmd {

struct Command {
  const char* id;           // stable, e.g. "transport.play"
  const char* name;         // shown in the list
  const char* category;     // shown in the list, searchable
  const char* defaultKeys;  // ';'-separated juce::KeyPress descriptions ("command" = Ctrl on Windows, Cmd on Mac)
};

const std::vector<Command>& commands();
const Command* find(const juce::String& id);
// Commands that make sense in this build (Recursive FX has no sampler; the standalone has state files).
bool availableHere(const Command& c, bool standalone);

// "ctrl + shift + Z" -> "Ctrl+Shift+Z", "spacebar" -> "Space".
juce::String prettyKey(const juce::KeyPress& k);
juce::String prettyKeys(const juce::Array<juce::KeyPress>& keys);
juce::String keysToText(const juce::Array<juce::KeyPress>& keys);     // XML form
juce::Array<juce::KeyPress> keysFromText(const juce::String& text);  // XML form
// Does the command match a search ("" matches all)? Looks at name, category, id and keys.
bool matches(const Command& c, const juce::Array<juce::KeyPress>& keys, const juce::String& query);

class KeyMap {
 public:
  KeyMap() { resetToDefaults(); }
  void resetToDefaults();
  const juce::Array<juce::KeyPress>& keysFor(const juce::String& id) const;
  void setKeys(const juce::String& id, const juce::Array<juce::KeyPress>& keys);
  // The command a key press runs ("" = none). Only commands in `onlyThese` if given.
  juce::String commandFor(const juce::KeyPress& k, const std::function<bool(const Command&)>& usable = {}) const;
  bool operator==(const KeyMap& o) const { return keys == o.keys; }

  std::unique_ptr<juce::XmlElement> toXml() const;
  // Returns false (and says why) if the file isn't a key command file we can use.
  bool fromXml(const juce::XmlElement& xml, juce::String& error);
  bool exportTo(const juce::File& f) const;
  bool importFrom(const juce::File& f, juce::String& error);

 private:
  std::map<juce::String, juce::Array<juce::KeyPress>> keys;
};

// The user's map, shared by every window of the app. Loaded from the settings file
// the first time it is used; save() writes it back.
KeyMap& userMap();
void save();
void setPersistence(bool on);  // the test app turns it off (never touches the owner's settings)
constexpr const char* kAppName = "Recursive";

}  // namespace keycmd
