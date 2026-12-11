#include "KeyCommandsWindow.h"

namespace {
constexpr int kTopH = 96, kBottomH = 112;

void useSoftware(juce::Component& c) {  // JUCE's Direct2D renderer lost text on the owner's PC
  if (auto* peer = c.getPeer()) {
    const int idx = peer->getAvailableRenderingEngines().indexOf("Software Renderer");
    if (idx >= 0 && peer->getCurrentRenderingEngine() != idx) peer->setCurrentRenderingEngine(idx);
  }
}

juce::File defaultBackupFile() {
  return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
      .getChildFile("Recursive").getChildFile("Recursive key commands.xml");
}
}  // namespace

KeyCommandsPanel::KeyCommandsPanel(bool sa) : standalone(sa) {
  setLookAndFeel(&look);
  setWantsKeyboardFocus(true);

  search.setTextToShowWhenEmpty("Search: a command, a category or a key (e.g. \"slice\", \"view\", \"ctrl\")", theme::dim);
  search.setColour(juce::TextEditor::backgroundColourId, theme::panel2);
  search.setColour(juce::TextEditor::textColourId, theme::text);
  search.setColour(juce::TextEditor::outlineColourId, theme::brassDark);
  search.setColour(juce::TextEditor::focusedOutlineColourId, theme::brass);
  search.setFont(juce::FontOptions(15.0f));
  search.onTextChange = [this] { refilter(); };
  search.onEscapeKey = [this] { search.clear(); refilter(); };
  addAndMakeVisible(search);

  list.setModel(this);
  list.setRowHeight(26);
  list.setColour(juce::ListBox::backgroundColourId, theme::screen);
  list.setColour(juce::ListBox::outlineColourId, theme::line);
  list.setOutlineThickness(1);
  list.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, theme::brassDark);
  addAndMakeVisible(list);

  assignBtn.setTooltip("Give the selected command a new key (replaces its keys). Or double-click a command.");
  addBtn.setTooltip("Give the selected command one more key (keeps the ones it has).");
  removeBtn.setTooltip("The selected command gets no key.");
  assignBtn.onClick = [this] { startAssign(false); };
  addBtn.onClick = [this] { startAssign(true); };
  removeBtn.onClick = [this] { removeKeys(); };
  cancelBtn.onClick = [this] { capturing = false; conflictWith.clear(); setStatus("Nothing changed."); updateButtons(); };
  swapBtn.onClick = [this] { resolveConflict(true); };
  resetBtn.onClick = [this] {
    juce::Component::SafePointer<KeyCommandsPanel> safe(this);
    juce::AlertWindow::showAsync(juce::MessageBoxOptions()
                                     .withIconType(juce::MessageBoxIconType::QuestionIcon)
                                     .withTitle("Reset to defaults")
                                     .withMessage("Put every command back on its original key? (Export first if you "
                                                  "want to keep your own keys.)")
                                     .withButton("Reset")
                                     .withButton("Cancel")
                                     .withAssociatedComponent(this),
                                 [safe](int r) { if (safe != nullptr && r == 1) safe->resetToDefaults(); });
  };
  exportBtn.onClick = [this] { exportFile(); };
  importBtn.onClick = [this] { importFile(); };
  for (auto* b : { &assignBtn, &addBtn, &removeBtn, &cancelBtn, &swapBtn, &resetBtn, &exportBtn, &importBtn }) {
    b->setWantsKeyboardFocus(false);
    addAndMakeVisible(*b);
  }
  exportBtn.setTooltip("Save your keys to an .xml file (a backup, e.g. for a new computer).");
  importBtn.setTooltip("Load keys from an .xml file saved with Export.");

  refilter();
  setStatus("Click a command, then Assign and press the keys you want.");
  setSize(680, 600);
}

KeyCommandsPanel::~KeyCommandsPanel() {
  list.setModel(nullptr);
  setLookAndFeel(nullptr);
}

void KeyCommandsPanel::paint(juce::Graphics& g) {
  g.fillAll(theme::bg);
  theme::logoMark(g, { 30.0f, 30.0f }, 34.0f, theme::phosphor, 1.4f);
  g.setColour(theme::text);
  g.setFont(juce::FontOptions(20.0f).withKerningFactor(0.25f));
  g.drawText("MY COMMANDS", 54, 14, 400, 30, juce::Justification::centredLeft);
  g.setColour(theme::dim);
  g.setFont(juce::FontOptions(12.0f));
  g.drawText("Saved for you in every project. Export keeps a copy that survives a new computer.", 54, 36, 600, 18,
             juce::Justification::centredLeft);

  // Column captions over the list.
  auto lb = list.getBounds();
  g.setColour(theme::brass);
  g.setFont(juce::FontOptions(11.0f, juce::Font::bold).withKerningFactor(0.12f));
  const int x = lb.getX() + 10, w = lb.getWidth() - 20;
  g.drawText("CATEGORY", x, lb.getY() - 16, 110, 14, juce::Justification::left);
  g.drawText("COMMAND", x + 110, lb.getY() - 16, 260, 14, juce::Justification::left);
  g.drawText("KEYS", x + w - 190, lb.getY() - 16, 190, 14, juce::Justification::right);

  // Status / question line.
  auto s = juce::Rectangle<int>(16, getHeight() - kBottomH + 10, getWidth() - 32, 40);
  if (capturing) {
    g.setColour(theme::phosphor.withAlpha(0.10f));
    g.fillRoundedRectangle(s.toFloat(), 4.0f);
    g.setColour(theme::phosphor.withAlpha(0.6f));
    g.drawRoundedRectangle(s.toFloat().reduced(0.5f), 4.0f, 1.0f);
  }
  g.setColour(statusWarn ? theme::warn : (capturing ? theme::phosphor : theme::text.withAlpha(0.85f)));
  g.setFont(juce::FontOptions(13.0f));
  g.drawFittedText(status, s.reduced(10, 2).withTrimmedRight(capturing ? 190 : 0), juce::Justification::centredLeft, 2);
}

void KeyCommandsPanel::resized() {
  auto r = getLocalBounds().reduced(16, 0);
  r.removeFromTop(62);
  search.setBounds(r.removeFromTop(28));
  r.removeFromTop(kTopH - 62 - 28 + 18);
  auto bottom = r.removeFromBottom(kBottomH);
  list.setBounds(r);
  auto status = bottom.withTrimmedTop(10).removeFromTop(40);
  auto qb = status.reduced(8, 7).removeFromRight(180);
  cancelBtn.setBounds(qb.removeFromRight(84));
  qb.removeFromRight(8);
  swapBtn.setBounds(qb);
  bottom.removeFromTop(58);
  auto row = bottom.removeFromTop(30);
  for (auto* b : { &assignBtn, &addBtn, &removeBtn }) { b->setBounds(row.removeFromLeft(108)); row.removeFromLeft(6); }
  for (auto* b : { &importBtn, &exportBtn, &resetBtn }) {
    b->setBounds(row.removeFromRight(b == &resetBtn ? 130 : 86));
    row.removeFromRight(6);
  }
}

void KeyCommandsPanel::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
  if (row < 0 || row >= int(shown.size())) return;
  const auto& c = *shown[size_t(row)];
  if (selected) {
    g.setColour(theme::phosphor.withAlpha(0.14f));
    g.fillRect(0, 0, w, h);
    g.setColour(theme::phosphor);
    g.fillRect(0, 2, 3, h - 4);
  } else if (row % 2 == 1) {
    g.setColour(theme::panel.withAlpha(0.6f));
    g.fillRect(0, 0, w, h);
  }
  g.setFont(juce::FontOptions(12.0f));
  g.setColour(theme::dim);
  g.drawText(c.category, 10, 0, 105, h, juce::Justification::centredLeft, true);
  g.setFont(juce::FontOptions(14.0f));
  g.setColour(theme::text);
  g.drawText(c.name, 120, 0, w - 330, h, juce::Justification::centredLeft, true);
  const auto keys = keycmd::prettyKeys(keycmd::userMap().keysFor(c.id));
  g.setColour(keys.isEmpty() ? theme::dim.withAlpha(0.5f) : theme::phosphor);
  g.setFont(juce::FontOptions(13.0f, keys.isEmpty() ? juce::Font::plain : juce::Font::bold));
  g.drawText(keys.isEmpty() ? juce::String("-") : keys, w - 210, 0, 200, h, juce::Justification::centredRight, true);
}

void KeyCommandsPanel::refilter() {
  const juce::String before = selectedId();
  shown.clear();
  for (auto& c : keycmd::commands())
    if (keycmd::availableHere(c, standalone) && keycmd::matches(c, keycmd::userMap().keysFor(c.id), search.getText()))
      shown.push_back(&c);
  list.updateContent();
  list.deselectAllRows();
  if (before.isNotEmpty()) selectCommand(before);
  list.repaint();
  updateButtons();
}

void KeyCommandsPanel::setSearch(const juce::String& text) {
  search.setText(text, false);
  refilter();
}

juce::String KeyCommandsPanel::visibleId(int row) const {
  return (row >= 0 && row < int(shown.size())) ? juce::String(shown[size_t(row)]->id) : juce::String();
}

void KeyCommandsPanel::selectCommand(const juce::String& id) {
  for (int i = 0; i < int(shown.size()); ++i)
    if (id == shown[size_t(i)]->id) { list.selectRow(i); return; }
}

juce::String KeyCommandsPanel::selectedId() const { return visibleId(list.getSelectedRow()); }

void KeyCommandsPanel::updateButtons() {
  const bool sel = selectedId().isNotEmpty();
  const bool busy = capturing;
  assignBtn.setEnabled(sel && !busy);
  addBtn.setEnabled(sel && !busy);
  removeBtn.setEnabled(sel && !busy && !keycmd::userMap().keysFor(selectedId()).isEmpty());
  for (auto* b : { &resetBtn, &exportBtn, &importBtn }) b->setEnabled(!busy);
  cancelBtn.setVisible(busy);
  swapBtn.setVisible(busy && conflictWith.isNotEmpty());
  swapBtn.setButtonText(capturingAdd ? "Move it here" : "Swap");
  repaint();
}

void KeyCommandsPanel::setStatus(const juce::String& s, bool warning) {
  status = s;
  statusWarn = warning;
  repaint();
}

void KeyCommandsPanel::changed() {
  keycmd::save();
  list.repaint();
  updateButtons();
}

void KeyCommandsPanel::startAssign(bool addKey) {
  const auto id = selectedId();
  const auto* c = keycmd::find(id);
  if (c == nullptr) { setStatus("Click a command in the list first.", true); return; }
  capturing = true;
  capturingAdd = addKey;
  capturingId = id;
  conflictWith.clear();
  setStatus(juce::String(addKey ? "Press one more key for \"" : "Press the new key for \"") + c->name +
            "\" (with Ctrl / Shift / Alt if you like)...");
  updateButtons();
  grabKeyboardFocus();
}

bool KeyCommandsPanel::keyPressed(const juce::KeyPress& k) {
  if (capturing && conflictWith.isEmpty()) { keyCaptured(k); return true; }
  if (k == juce::KeyPress::returnKey && selectedId().isNotEmpty()) { startAssign(false); return true; }
  return false;
}

void KeyCommandsPanel::keyCaptured(const juce::KeyPress& k) {
  if (!capturing) return;
  const auto* me = keycmd::find(capturingId);
  if (me == nullptr) { capturing = false; updateButtons(); return; }
  if (!k.isValid() || k.getKeyCode() == ';') {
    setStatus("That key can't be used. Press another one, or Cancel.", true);
    return;
  }
  pendingKey = k;
  // Is the key taken by another command (that works in this build)?
  const auto other = keycmd::userMap().commandFor(k, [this](const keycmd::Command& c) {
    return capturingId != c.id && keycmd::availableHere(c, standalone);
  });
  if (other.isNotEmpty()) {
    conflictWith = other;
    setStatus(keycmd::prettyKey(k) + " is already used by \"" + keycmd::find(other)->name + "\". " +
                  (capturingAdd ? "Move it here, or cancel?" : "Swap the two commands' keys, or cancel?"),
              true);
    updateButtons();
    return;
  }
  apply(capturingId, k, capturingAdd);
  capturing = false;
  setStatus(juce::String("\"") + me->name + "\" now: " + keycmd::prettyKeys(keycmd::userMap().keysFor(capturingId)) + ".");
  changed();
}

void KeyCommandsPanel::apply(const juce::String& id, const juce::KeyPress& k, bool add) {
  auto& map = keycmd::userMap();
  juce::Array<juce::KeyPress> keys;
  if (add) keys = map.keysFor(id);
  if (!keys.contains(k)) keys.add(k);
  map.setKeys(id, keys);
}

void KeyCommandsPanel::resolveConflict(bool swap) {
  if (!capturing || conflictWith.isEmpty()) return;
  if (!swap) { cancelBtn.onClick(); return; }
  auto& map = keycmd::userMap();
  const auto oldMine = map.keysFor(capturingId);
  auto theirs = map.keysFor(conflictWith);
  theirs.removeAllInstancesOf(pendingKey);
  if (!capturingAdd)  // a real swap: they get what this command had
    for (auto& k : oldMine)
      if (!(k == pendingKey) && !theirs.contains(k)) theirs.add(k);
  map.setKeys(conflictWith, theirs);
  apply(capturingId, pendingKey, capturingAdd);
  const auto* me = keycmd::find(capturingId);
  const auto* them = keycmd::find(conflictWith);
  const auto theirKeys = keycmd::prettyKeys(map.keysFor(conflictWith));
  setStatus(juce::String("\"") + me->name + "\" now: " + keycmd::prettyKeys(map.keysFor(capturingId)) + ".   \"" +
            them->name + "\": " + (theirKeys.isEmpty() ? juce::String("no key") : theirKeys) + ".");
  capturing = false;
  conflictWith.clear();
  changed();
}

void KeyCommandsPanel::removeKeys() {
  const auto id = selectedId();
  if (const auto* c = keycmd::find(id)) {
    keycmd::userMap().setKeys(id, {});
    setStatus(juce::String("\"") + c->name + "\" has no key now.");
    changed();
  }
}

void KeyCommandsPanel::resetToDefaults() {
  keycmd::userMap().resetToDefaults();
  capturing = false;
  conflictWith.clear();
  setStatus("Every command is back on its original key.");
  changed();
  refilter();
}

void KeyCommandsPanel::exportFile() {
  const auto start = defaultBackupFile();
  start.getParentDirectory().createDirectory();
  chooser = std::make_unique<juce::FileChooser>("Export my commands", start, "*.xml");
  juce::Component::SafePointer<KeyCommandsPanel> safe(this);
  chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                           juce::FileBrowserComponent::warnAboutOverwriting,
                       [safe](const juce::FileChooser& fc) {
                         if (safe == nullptr) return;
                         auto f = fc.getResult();
                         if (f == juce::File()) return;
                         if (!f.hasFileExtension("xml")) f = f.withFileExtension("xml");
                         if (keycmd::userMap().exportTo(f))
                           safe->setStatus("Exported to " + f.getFullPathName());
                         else
                           safe->setStatus("Couldn't write " + f.getFullPathName(), true);
                       });
}

void KeyCommandsPanel::importFile() {
  chooser = std::make_unique<juce::FileChooser>("Import my commands", defaultBackupFile(), "*.xml");
  juce::Component::SafePointer<KeyCommandsPanel> safe(this);
  chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                       [safe](const juce::FileChooser& fc) {
                         if (safe == nullptr) return;
                         const auto f = fc.getResult();
                         if (!f.existsAsFile()) return;
                         juce::String err;
                         if (keycmd::userMap().importFrom(f, err)) {
                           safe->setStatus("Imported " + f.getFileName() + ".");
                           safe->changed();
                           safe->refilter();
                         } else {
                           safe->setStatus(err, true);
                         }
                       });
}

// ---- Window -------------------------------------------------------------------

KeyCommandsWindow::KeyCommandsWindow(bool standalone, std::function<void()> closed)
    : juce::DocumentWindow("Recursive - My commands", theme::bg, juce::DocumentWindow::closeButton),
      onClose(std::move(closed)) {
  content = new KeyCommandsPanel(standalone);
  setContentOwned(content, true);
  setUsingNativeTitleBar(true);
  setResizable(true, false);
  setResizeLimits(520, 420, 1400, 1600);
  setAlwaysOnTop(true);  // stays above the plugin window in a DAW
  centreWithSize(getWidth(), getHeight());
  setVisible(true);
  useSoftware(*this);
  toFront(true);
}

void KeyCommandsWindow::closeButtonPressed() {
  if (onClose) juce::MessageManager::callAsync(onClose);  // the owner deletes us, not from inside our own call
}
