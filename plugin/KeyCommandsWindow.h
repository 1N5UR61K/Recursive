// Settings > "My commands...": browse, search and assign the key commands, reset
// them, and export / import them as an .xml backup.
#pragma once
#include "KeyCommands.h"
#include "PluginEditor.h"

class KeyCommandsPanel : public juce::Component, private juce::ListBoxModel {
 public:
  explicit KeyCommandsPanel(bool standalone);
  ~KeyCommandsPanel() override;
  void paint(juce::Graphics&) override;
  void resized() override;
  bool keyPressed(const juce::KeyPress&) override;

  // Also used by the test app.
  void setSearch(const juce::String& text);
  int visibleCount() const { return int(shown.size()); }
  juce::String visibleId(int row) const;
  void selectCommand(const juce::String& id);
  juce::String selectedId() const;
  void startAssign(bool addKey);                // then press a key (or call keyCaptured)
  void keyCaptured(const juce::KeyPress& k);
  bool hasConflict() const { return conflictWith.isNotEmpty(); }
  void resolveConflict(bool swap);              // swap = the other command gets this one's old keys
  void removeKeys();
  void resetToDefaults();                       // no question asked (the button asks first)
  juce::String message() const { return status; }

 private:
  int getNumRows() override { return int(shown.size()); }
  void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
  void selectedRowsChanged(int) override { updateButtons(); }
  void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { startAssign(false); }
  void refilter();
  void updateButtons();
  void changed();  // the map changed: save, redraw
  void setStatus(const juce::String& s, bool warning = false);
  void apply(const juce::String& id, const juce::KeyPress& k, bool add);
  void exportFile();
  void importFile();

  bool standalone;
  GrimoireLook look;
  juce::TextEditor search;
  juce::ListBox list;
  juce::TextButton assignBtn { "Assign..." }, addBtn { "Add key..." }, removeBtn { "Remove keys" },
      cancelBtn { "Cancel" }, swapBtn { "Swap" }, resetBtn { "Reset to defaults" }, exportBtn { "Export..." },
      importBtn { "Import..." };
  std::vector<const keycmd::Command*> shown;
  // Assigning: waiting for a key / a conflict to settle.
  bool capturing = false, capturingAdd = false;
  juce::String capturingId, conflictWith;
  juce::KeyPress pendingKey;
  juce::String status;
  bool statusWarn = false;
  std::unique_ptr<juce::FileChooser> chooser;
  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(KeyCommandsPanel)
};

class KeyCommandsWindow : public juce::DocumentWindow {
 public:
  KeyCommandsWindow(bool standalone, std::function<void()> onClose);
  void closeButtonPressed() override;
  KeyCommandsPanel& panel() { return *content; }

 private:
  KeyCommandsPanel* content;
  std::function<void()> onClose;
};
