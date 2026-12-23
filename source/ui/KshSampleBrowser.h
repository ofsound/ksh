#pragma once
#include "KshProjectBrowser.h"
#include "KshSwingImport.h"
#if JUCE_IOS
 #include "../platform/KshIOSFileDrop.h"
#endif
#include "KshEditorController.h"

namespace ksh::ui
{
    // Folder scans and decoding run on the import pool. No project edits until Use Sample.
    class SampleBrowser final : public juce::Component, private juce::Timer
    {
        struct Rows final : juce::ListBoxModel
        {
            SampleBrowser& owner;
            const bool folders;
            std::vector<juce::File> entries;
            juce::ListBox list;
            Rows (SampleBrowser& b, bool directories)
                : owner (b), folders (directories), list (directories ? "Sample folders" : "Samples", this)
            {
                list.setColour (juce::ListBox::backgroundColourId, Palette::controls.app);
                list.setRowHeight (42);
                list.setWantsKeyboardFocus (false);
                list.getViewport()->setSingleStepSizes (12, 12);
                owner.addAndMakeVisible (list);
            }
            int getNumRows() override { return static_cast<int> (entries.size()); }
            juce::String getNameForRow (int row) override
            {
                return juce::isPositiveAndBelow (row, getNumRows()) ? entries[static_cast<size_t> (row)].getFileName() : juce::String();
            }
            void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool highlighted) override
            {
                if (!juce::isPositiveAndBelow (row, getNumRows())) return;
                auto area = juce::Rectangle<float> (static_cast<float> (w), static_cast<float> (h)).reduced (12, 0);
                if (highlighted) g.fillAll (Palette::accent.withAlpha (0.16f));
                if (folders)
                    phoneMenu::drawIcon (g, phoneMenu::folder, area.removeFromLeft (26).withSizeKeepingCentre (17, 17), Palette::accent);
                else
                {
                    const auto dot = area.removeFromLeft (18).withSizeKeepingCentre (6, 6);
                    g.setColour (highlighted ? Palette::accent : Palette::controls.border);
                    g.fillEllipse (dot);
                }
                text (g, getNameForRow (row), area, 16, highlighted ? Palette::accent : Palette::text, true, juce::Justification::centredLeft);
            }
            void selectedRowsChanged (int row) override
            {
                if (!juce::isPositiveAndBelow (row, getNumRows())) return;
                const auto file = entries[static_cast<size_t> (row)];
                if (!folders)
                {
                    owner.listen (file);
                    return;
                }
                if (file == owner.folder) return;
                // JUCE also selects rows via accessibility. Replace the list only
                // after the current input event has finished using its row.
                juce::MessageManager::callAsync ([safe = SafePointer<SampleBrowser> (&owner), id = owner.scan, row, file]
                {
                    if (safe && id == safe->scan && safe->folders.list.getSelectedRow() == row)
                    {
                        safe->grabFocus();
                        safe->navigate (file);
                    }
                });
            }
            void listBoxItemClicked (int row, const juce::MouseEvent&) override
            {
                owner.grabFocus();
                if (!folders && juce::isPositiveAndBelow (row, getNumRows()) && owner.replay.isEnabled())
                    owner.audition();
            }
            void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
            {
                if (!folders && juce::isPositiveAndBelow (row, getNumRows()) && owner.selected == entries[static_cast<size_t> (row)])
                    owner.accept();
            }
            void replace (std::vector<juce::File> items)
            {
                list.deselectAllRows();
                entries = std::move (items);
                list.updateContent();
                list.setVerticalPosition (0);
                list.repaint();
            }
        };

    public:
        SampleBrowser (EditorController& c, juce::PropertiesFile& settings, juce::ThreadPool& pool)
            : controller (c), prefs (settings), workers (pool)
        {
            setTitle ("Sample browser");
            setWantsKeyboardFocus (true);
            for (auto* b : { &rootButton, &up, &factory, &replay, &cancel, &use })
            {
                addAndMakeVisible (*b);
                b->setWantsKeyboardFocus (false);
                b->getProperties().set ("insetProjectArtwork", true);
            }
            use.setToggleState (true, juce::dontSendNotification);
            addAndMakeVisible (autoPlay);
            autoPlay.setClickingTogglesState (true);
            autoPlay.setWantsKeyboardFocus (false);
            autoPlay.setToggleState (prefs.getBoolValue ("auditionSamples", true), juce::dontSendNotification);
            autoPlay.setTooltip ("Play a hit on selection. Turn off to hear just the running pattern.");
            autoPlay.onClick = [this] { prefs.setValue ("auditionSamples", autoPlay.getToggleState()); };
            addAndMakeVisible (search);
            search.setIndents (10, 0);
            search.setJustification (juce::Justification::centredLeft);
            search.setTextToShowWhenEmpty ("Filter samples", Palette::faint);
            search.setTitle ("Filter samples in this folder");
            search.onTextChange = [this] { resetSelection(); filter(); };
            search.onEscapeKey = [this] { search.clear(); grabFocus(); };
            search.onReturnKey = [this] { grabFocus(); step (1); };
            rootButton.onClick = [this] { chooseFolder(); };
            up.onClick = [this] { parentFolder(); };
            cancel.onClick = [this] { close(); };
            replay.onClick = [this] { audition(); };
            use.onClick = [this] { accept(); };
            factory.onClick = [this]
            {
                resetSelection();
                files.list.deselectAllRows();
                candidate = {};
                showCandidate (juce::String (TrackSound::names[static_cast<size_t> (module)]) + " " + juce::String (slot + 1));
            };
        }

        std::function<void (juce::String)> report;
        std::function<void()> onDismiss;
        ~SampleBrowser() override { controller.processor.clearSamplePreview(); }

        // The header and footer stay live. Leave the browser when navigating away,
        // while letting transport controls audition the pattern against a candidate.
        void mouseDown (const juce::MouseEvent& event) override
        {
            if (!isVisible() || event.originalComponent == this || isParentOf (event.originalComponent)) return;
            const auto icon = event.originalComponent->getProperties()["icon"].toString();
            if (icon != "play" && icon != "stop") close();
        }

        void open (int index, juce::File dropped = {}, std::shared_ptr<juce::TemporaryFile> staged = {}, juce::String original = {})
        {
            controller.finishWheelEdit();
            controller.refresh();
            if (controller.editing() || !juce::isPositiveAndBelow (index, controller.state.playback.channelCount)) return;
            const auto& channel = controller.state.playback.channels[static_cast<size_t> (index)];
            if (!channel.sound.enabled) return;
            ++scan;
            resetSelection();
            track = index;
            epoch = controller.state.documentEpoch;
            module = channel.sound.selected;
            slot = channel.sound.current().sampleIndex;
            initial = channel.userSample;
            title = "Track " + juce::String (index + 1) + "  /  User Sample";
            factory.setEnabled (initial.matches (channel.sound));
            if (dropped != juce::File() && !dropped.isDirectory())
            {
                listen (dropped, true, std::move (staged), original);
                return;
            }
            setVisible (true);
            toFront (false);
            grabFocus();
            startTimerHz (5);
            if (root == juce::File())
            {
               #if JUCE_MAC
                root = access.restoreBookmark (prefs.getValue ("sampleFolderBookmark"));
               #elif JUCE_IOS
                root = IOSFileDrop::sampleFolder (prefs, {}, access);
               #endif
                if (root == juce::File())
                {
                   #if JUCE_IOS
                    root = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
                   #else
                    const auto music = juce::File::getSpecialLocation (juce::File::userMusicDirectory);
                    const auto samples = music.getChildFile ("Samples");
                    root = juce::File (prefs.getValue ("sampleRoot", (samples.isDirectory() ? samples : music).getFullPathName()));
                   #endif
                }
                folder = root;
                const auto last = prefs.getValue ("sampleFolder");
                if (juce::File::isAbsolutePath (last) && juce::File (last).isAChildOf (root)) folder = juce::File (last);
            }
            if (dropped != juce::File() && dropped.isDirectory()) setRoot (dropped);
            else navigate (folder);
        }

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key == juce::KeyPress::escapeKey) close();
            else if (key == juce::KeyPress::returnKey) accept();
            else if (key == juce::KeyPress::spaceKey) audition();
            else if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey) step (key == juce::KeyPress::downKey ? 1 : -1);
            else if (key == juce::KeyPress::leftKey || key == juce::KeyPress::backspaceKey) parentFolder();
            else if (key.getTextCharacter() == '/') search.grabKeyboardFocus();
            else return false;
            return true;
        }

        void resized() override
        {
            auto area = getLocalBounds().reduced (getWidth() < 900 ? 14 : 30, 12);
            auto header = area.removeFromTop (46);
            rootButton.setBounds (header.removeFromLeft (152));
            up.setBounds (header.removeFromLeft (66));
            heading = header;
            path = area.removeFromTop (42);
            layoutPath();
            auto actions = area.removeFromBottom (48);
            factory.setBounds (actions.removeFromLeft (124));
            replay.setBounds (actions.removeFromLeft (94));
            autoPlay.setBounds (actions.removeFromLeft (std::clamp (actions.getWidth() - 244, 0, 128)));
            use.setBounds (actions.removeFromRight (144));
            cancel.setBounds (actions.removeFromRight (100));
            footer = area.removeFromBottom (getHeight() > 500 ? 84 : 48);
            auto left = area.removeFromLeft (area.getWidth() / 3);
            area.removeFromLeft (12);
            search.setBounds (area.removeFromTop (42));
            foldersHeading = left.removeFromTop (42);
            folders.list.setBounds (left.withTrimmedTop (5));
            files.list.setBounds (area.withTrimmedTop (5));
        }

        void paint (juce::Graphics& g) override
        {
            paintProjectPane (g, getLocalBounds().toFloat());
            const auto left = juce::Justification::centredLeft;
            text (g, title, heading.toFloat(), getWidth() > 900 ? 23 : 17, Palette::text, true, juce::Justification::centredRight);
            for (const auto& button : breadcrumbs)
                if (button->isVisible() && button->getX() > path.getX())
                    text (g, "/", button->getBounds().toFloat().withX (static_cast<float> (button->getX() - 12)).withWidth (12),
                          16, Palette::muted, true, juce::Justification::centred);
            text (g, "Folders", foldersHeading.toFloat(), 17, Palette::text, true, left);
            for (auto* rows : { &folders, &files })
            {
                g.setColour (Palette::controls.border);
                g.drawRect (rows->list.getBounds().expanded (1));
            }
            auto info = footer.toFloat();
            if (candidate.audio)
            {
                auto wave = info.removeFromRight (info.getWidth() * 0.38f).reduced (10, 6);
                g.setColour (Palette::accent);
                for (size_t i = 0; i < peaks.size(); ++i)
                {
                    const float x = wave.getX() + wave.getWidth() * static_cast<float> (i) / static_cast<float> (peaks.size());
                    const float h = std::max (0.6f, peaks[i] * wave.getHeight() * 0.5f);
                    g.drawVerticalLine (juce::roundToInt (x), wave.getCentreY() - h, wave.getCentreY() + h);
                }
            }
            text (g, message, info, 16, Palette::text, true, left);
        }

    private:
        EditorController& controller;
        juce::PropertiesFile& prefs;
        juce::ThreadPool& workers;
        Rows folders { *this, true }, files { *this, false };
        juce::TextButton rootButton { "Choose Folder" }, up { "Up" }, factory { "Built-in" }, replay { "Replay" }, cancel { "Cancel" }, use { "Use Sample" };
        juce::TextButton autoPlay { "Auto Play" };
        juce::TextEditor search;
        juce::Rectangle<int> heading, path, foldersHeading, footer;
        juce::String title, message;
        std::vector<std::unique_ptr<ProjectBrowser::BrowserButton>> breadcrumbs;
        juce::File root, folder, selected;
        std::vector<juce::File> allFiles;
        std::unique_ptr<juce::FileChooser> chooser;
       #if JUCE_MAC
        MacProjectFiles access;
       #elif JUCE_IOS
        std::shared_ptr<void> access;
       #endif
        int track = -1, module = 0, slot = 0;
        std::shared_ptr<std::atomic<bool>> pending;
        uint64_t epoch = 0, scan = 0, request = 0;
        UserSample candidate, initial;
        std::array<float, 256> peaks {};
        bool commitWhenReady = false;

        void grabFocus() { if (isShowing()) grabKeyboardFocus(); }
        void timerCallback() override
        {
            if (epoch != controller.processor.getUiBridge().getDocumentEpoch()) close();
        }
        void close()
        {
            stopTimer();
            ++scan;
            ++request;
            if (pending) pending->store (false);
            controller.processor.clearSamplePreview();
            candidate = initial = {};
            const bool restoreFocus = isVisible();
            setVisible (false);
            if (restoreFocus && onDismiss) onDismiss();
        }
        void chooseFolder()
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose your sample library", root, juce::String(), true, false, this);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [safe = SafePointer<SampleBrowser> (this)] (const juce::FileChooser& picker)
                {
                    if (safe && safe->isVisible() && picker.getResult() != juce::File()) safe->setRoot (picker.getResult());
                });
        }
        void setRoot (juce::File dir)
        {
           #if JUCE_MAC
            const auto bookmark = MacProjectFiles::makeBookmark (dir);
            prefs.setValue ("sampleFolderBookmark", bookmark);
            const auto restored = access.restoreBookmark (bookmark);
            if (restored != juce::File()) dir = restored;
           #elif JUCE_IOS
            dir = IOSFileDrop::sampleFolder (prefs, chooser->getURLResult(), access);
            if (dir == juce::File()) return;
           #endif
            prefs.setValue ("sampleRoot", dir.getFullPathName());
            root = dir;
            navigate (dir);
        }
        void parentFolder()
        {
            if (folder != root) navigate (folder.getParentDirectory());
        }
        void resetSelection()
        {
            ++request;
            if (pending) pending->store (false);
            commitWhenReady = false;
            selected = juce::File();
            candidate = {};
            use.setEnabled (false);
            replay.setEnabled (false);
            controller.processor.clearSamplePreview();
        }
        void layoutPath()
        {
            // Keep the deepest folders available even in a compact host.
            int space = path.getWidth();
            for (auto& button : breadcrumbs)
            {
                const int width = button->preferredWidth (std::min (320, path.getWidth()));
                button->setVisible (width <= space);
                button->setSize (width, path.getHeight());
                space -= width + 12;
            }
            int x = path.getX();
            for (auto it = breadcrumbs.rbegin(); it != breadcrumbs.rend(); ++it)
                if ((*it)->isVisible())
                {
                    (*it)->setTopLeftPosition (x, path.getY());
                    x += (*it)->getWidth() + 12;
                }
        }
        void navigate (juce::File dir)
        {
            resetSelection();
            folder = dir;
            up.setEnabled (folder != root);
            breadcrumbs.clear();
            for (auto part = folder; ; part = part.getParentDirectory())
            {
                auto& button = *breadcrumbs.emplace_back (std::make_unique<ProjectBrowser::BrowserButton> (
                    part.getFileName(), ProjectBrowser::Glyph::none, true));
                button.setWantsKeyboardFocus (false);
                button.setToggleState (part == folder, juce::dontSendNotification);
                button.onClick = [this, part] { grabFocus(); navigate (part); };
                addChildComponent (button);
                if (part == root || part == part.getParentDirectory()) break;
            }
            layoutPath();
            prefs.setValue ("sampleFolder", folder.getFullPathName());
            allFiles.clear();
            search.setText ({}, false);
            folders.replace ({});
            files.replace ({});
            message = "Reading folder...";
            repaint();
            workers.addJob ([safe = SafePointer<SampleBrowser> (this), dir, atRoot = dir == root, id = ++scan]
            {
                std::vector<juce::File> dirs, audio;
                for (const auto& item : juce::RangedDirectoryIterator (dir, false, "*", juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
                {
                    if (item.isDirectory()) dirs.push_back (item.getFile());
                    else if (isDrumAudioFile (item.getFile())) audio.push_back (item.getFile());
                }
                if (dirs.empty() && !atRoot)
                    for (const auto& sibling : dir.getParentDirectory().findChildFiles (juce::File::findDirectories | juce::File::ignoreHiddenFiles, false))
                        dirs.push_back (sibling);
                const auto order = [] (const auto& a, const auto& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; };
                std::sort (dirs.begin(), dirs.end(), order);
                std::sort (audio.begin(), audio.end(), order);
                juce::MessageManager::callAsync ([safe, id, children = std::move (dirs), hits = std::move (audio)] () mutable
                {
                    if (!safe || id != safe->scan) return;
                    safe->folders.replace (std::move (children));
                    const auto& visible = safe->folders.entries;
                    const auto it = std::find (visible.begin(), visible.end(), safe->folder);
                    if (it != visible.end()) safe->folders.list.selectRow (static_cast<int> (it - visible.begin()));
                    safe->allFiles = std::move (hits);
                    safe->filter();
                });
            });
        }
        void filter()
        {
            const auto query = search.getText().trim();
            std::vector<juce::File> matches;
            for (const auto& file : allFiles)
                if (query.isEmpty() || file.getFileName().containsIgnoreCase (query)) matches.push_back (file);
            files.replace (std::move (matches));
            if (selected == juce::File() && !use.isEnabled())
                message = files.entries.empty() ? "No samples here. Open a folder or choose another library."
                    : "Select a sample to audition  /  Up and Down to step  /  Return to use";
            repaint();
        }
        void step (int delta)
        {
            if (files.entries.empty()) return;
            const int current = files.list.getSelectedRow();
            const int row = std::clamp (current < 0 ? 0 : current + delta, 0, files.getNumRows() - 1);
            if (current == row) audition();
            else files.list.selectRow (row);
            files.list.scrollToEnsureRowIsOnscreen (row);
        }
        void listen (juce::File file, bool direct = false, std::shared_ptr<juce::TemporaryFile> staged = {}, juce::String original = {})
        {
            selected = file;
            commitWhenReady = direct;
            candidate = {};
            use.setEnabled (false);
            replay.setEnabled (false);
            message = "Loading " + file.getFileName();
            repaint();
            if (pending) pending->store (false);
            pending = std::make_shared<std::atomic<bool>> (true);
            workers.addJob ([safe = SafePointer<SampleBrowser> (this), id = ++request, file, staged, original, active = pending]
            {
                if (!active->load()) return;
                juce::ignoreUnused (staged);
                UserSample decoded;
                const auto result = SoundEngine::readOneShot (file, decoded);
                if (original.isNotEmpty()) decoded.name = (original.containsChar ('.') ? original.upToLastOccurrenceOf (".", false, true) : original).substring (0, 120).toStdString();
                juce::MessageManager::callAsync ([safe, id, sample = std::move (decoded), result] () mutable
                {
                    if (!safe || safe->request != id) return;
                    if (result.failed())
                    {
                        safe->resetSelection();
                        safe->files.list.deselectAllRows();
                        safe->message = result.getErrorMessage();
                        if (!safe->isVisible() && safe->report) safe->report (safe->message);
                        safe->repaint();
                        return;
                    }
                    sample.module = safe->module;
                    sample.slot = safe->slot;
                    safe->candidate = std::move (sample);
                    safe->showCandidate (juce::String (safe->candidate.name));
                });
            });
        }
        void showCandidate (juce::String label)
        {
            message = label;
            peaks.fill (0);
            if (candidate.audio && initial.audio && !initial.matches (controller.state.playback.channels[static_cast<size_t> (track)].sound))
                message = "Replaces " + juce::String (initial.name) + " on this track";
            if (candidate.audio)
            {
                const auto& data = candidate.audio->samples;
                for (size_t i = 0; i < data.size(); ++i)
                {
                    auto& peak = peaks[i * peaks.size() / data.size()];
                    peak = std::max (peak, std::abs (data[i]));
                }
            }
            if (!controller.processor.setTrackSample (track, epoch, candidate, true)) { close(); return; }
            use.setEnabled (true);
            replay.setEnabled (true);
            if (autoPlay.getToggleState() || !isVisible()) audition();
            repaint();
            if (commitWhenReady) accept();
        }
        void audition()
        {
            if (replay.isEnabled()) (void) controller.processor.auditionTrackFromUi (track);
        }
        void accept()
        {
            if (!use.isEnabled())
            {
                if (selected != juce::File()) commitWhenReady = true;
                return;
            }
            controller.refresh();
            if (controller.state.playback.channels[static_cast<size_t> (track)].userSample != initial
                || !controller.useSample (track, epoch, candidate))
            {
                resetSelection();
                message = "Track changed. Reopen the sample browser.";
                if (!isVisible() && report) report (message);
                repaint();
                return;
            }
            if (!isVisible() && report) report ("Track " + juce::String (track + 1) + "  /  " + juce::String (candidate.name));
            close();
        }
    };
}
