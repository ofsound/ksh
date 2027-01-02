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
            juce::MouseCursor getMouseCursorForRow (int row) override
            {
                return juce::isPositiveAndBelow (row, getNumRows()) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor;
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
                if (folders && owner.favorites.getToggleState())
                {
                    const auto parent = entries[static_cast<size_t> (row)].getParentDirectory();
                    text (g, parent.getFullPathName(), area.removeFromBottom (17), 12, Palette::muted, false, juce::Justification::centredLeft);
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
                if (file == owner.folder && !owner.favorites.getToggleState()) return;
                // JUCE also selects rows via accessibility. Replace the list only
                // after the current input event has finished using its row.
                juce::MessageManager::callAsync ([safe = SafePointer<SampleBrowser> (&owner), id = owner.scan, row, file]
                {
                    if (safe && id == safe->scan && safe->folders.list.getSelectedRow() == row)
                    {
                        safe->grabFocus();
                        if (safe->favorites.getToggleState()) safe->openFavorite (file);
                        else safe->navigate (file);
                    }
                });
            }
            void listBoxItemClicked (int row, const juce::MouseEvent& event) override
            {
                owner.grabFocus();
                if (!folders && event.getNumberOfClicks() == 1 && juce::isPositiveAndBelow (row, getNumRows()) && owner.replay.isEnabled())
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
            addAndMakeVisible (favorite);
            addAndMakeVisible (favorites);
            favorite.setWantsKeyboardFocus (false);
            favorites.setWantsKeyboardFocus (false);
            favorites.setTitle ("Favorite sample folders");
            favorites.setToggleable (true);
            favorite.onClick = [this] { toggleFavorite(); };
            favorites.onClick = [this]
            {
                if (favorites.getToggleState()) navigate (folder);
                else showFavorites();
            };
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
            loadFavorites();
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

        bool portraitPhone = false;
        void resized() override
        {
            auto area = getLocalBounds().reduced (getWidth() < 900 ? 14 : 30, 12);
            auto header = area.removeFromTop (46);
            rootButton.setBounds (header.removeFromLeft (portraitPhone ? 128 : 152));
            up.setBounds (header.removeFromLeft (portraitPhone ? 48 : 66));
            favorites.setBounds (header.removeFromLeft (favorites.preferredWidth (140)));
            heading = portraitPhone ? area.removeFromTop (27) : header;
            path = area.removeFromTop (42);
            favorite.setBounds (path.removeFromRight (44));
            layoutPath();
            auto actions = area.removeFromBottom (48);
            auto auditionRow = portraitPhone ? area.removeFromBottom (48) : actions;
            factory.setBounds (auditionRow.removeFromLeft (portraitPhone ? 88 : 124));
            replay.setBounds (auditionRow.removeFromLeft (portraitPhone ? 84 : 94));
            autoPlay.setBounds (auditionRow.removeFromLeft (portraitPhone ? auditionRow.getWidth() : std::clamp (auditionRow.getWidth() - 244, 0, 128)));
            if (!portraitPhone) actions = auditionRow;
            use.setBounds (actions.removeFromRight (144));
            cancel.setBounds (actions.removeFromRight (100));
            // Keep the lists stationary while stepping between samples.
            const int previewHeight = std::clamp (getHeight() / 5, 56, 160);
            footer = area.removeFromBottom (std::min (previewHeight, std::max (48, area.getHeight() - 132)));
            if (use.isEnabled()) updateWaveform();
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
            text (g, favorites.getToggleState() ? "Favorite folders" : "Folders", foldersHeading.toFloat(), 17, Palette::text, true, left);
            for (auto* rows : { &folders, &files })
            {
                g.setColour (Palette::controls.border);
                g.drawRect (rows->list.getBounds().expanded (1));
            }
            auto info = footer.toFloat();
            if (!use.isEnabled() || duration.isEmpty())
            {
                text (g, message, info, 16, Palette::text, true, left);
                return;
            }

            auto details = info.removeFromLeft (info.getWidth() / 3).withTrimmedRight (14);
            const bool tall = details.getHeight() >= 100;
            const bool replacing = candidate.audio && initial.audio
                && !initial.matches (controller.state.playback.channels[static_cast<size_t> (track)].sound);
            const float line = tall ? 29.0f : 21.0f;
            details = details.withSizeKeepingCentre (details.getWidth(), line * (replacing ? 3 : 2));
            text (g, message, details.removeFromTop (line), tall ? 22 : 17, Palette::text, true, left);
            text (g, duration, details.removeFromTop (line), tall ? 19 : 15, Palette::accent, true, left);
            if (replacing)
                text (g, "Replaces " + juce::String (initial.name), details, 14, Palette::muted, false, left);

            const auto plot = waveformBounds();
            g.setColour (Palette::app);
            g.fillRoundedRectangle (plot.expanded (8, 4), 5);
            g.setColour (Palette::muted.withAlpha (0.18f));
            for (int i = 1; i < 8; ++i)
            {
                const float x = plot.getX() + plot.getWidth() * static_cast<float> (i) / 8;
                g.drawVerticalLine (juce::roundToInt (x), plot.getY(), plot.getBottom());
            }
            g.setColour (Palette::accent.withAlpha (0.42f));
            g.drawHorizontalLine (juce::roundToInt (plot.getCentreY()), plot.getX(), plot.getRight());
            g.setColour (Palette::accent);
            g.fillPath (waveform);
        }

    private:
        EditorController& controller;
        juce::PropertiesFile& prefs;
        juce::ThreadPool& workers;
        Rows folders { *this, true }, files { *this, false };
        juce::TextButton rootButton { "Choose Folder" }, up { "Up" }, factory { "Built-in" }, replay { "Replay" }, cancel { "Cancel" }, use { "Use Sample" };
        ProjectBrowser::FavoriteButton favorite { "Favorite sample folder" };
        ProjectBrowser::BrowserButton favorites { "Favorites", ProjectBrowser::Glyph::favorite };
        struct FavoriteFolder
        {
            juce::File dir, library;
            juce::String bookmark;
        };
        std::vector<FavoriteFolder> savedFolders;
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
        juce::Path waveform;
        juce::String duration;

        juce::Rectangle<float> waveformBounds() const
        {
            auto area = footer.toFloat().withTrimmedLeft (static_cast<float> (footer.getWidth() / 3 + 12));
            return area.reduced (8, area.getHeight() >= 100 ? 16.0f : 10.0f);
        }

        void updateWaveform()
        {
            waveform.clear();
            duration.clear();
            if (track < 0) return;
            const auto& sound = controller.state.playback.channels[static_cast<size_t> (track)].sound;
            const auto& audio = candidate.audio ? *candidate.audio : SoundEngine::waveform (sound.factorySampleIndex());
            const auto& data = audio.samples;
            if (data.empty() || audio.sampleRate <= 0) return;
            const auto seconds = static_cast<double> (data.size()) / audio.sampleRate;
            duration = seconds < 1 ? juce::String (juce::roundToInt (seconds * 1000)) + " ms"
                                   : juce::String (seconds, 3) + " s";
            const auto plot = waveformBounds();
            if (plot.isEmpty()) return;
            // Cache signed extrema at display resolution so short transients survive downsampling.
            const auto columns = static_cast<size_t> (std::max (1, juce::roundToInt (plot.getWidth())));
            const float width = plot.getWidth() / static_cast<float> (columns);
            const auto range = juce::FloatVectorOperations::findMinAndMax (data.data(), static_cast<int> (data.size()));
            const float scale = plot.getHeight() * 0.47f / std::max ({ 0.001f, -range.getStart(), range.getEnd() });
            for (size_t i = 0; i < columns; ++i)
            {
                const auto first = i * data.size() / columns;
                const auto last = std::max (first + 1, (i + 1) * data.size() / columns);
                const auto span = juce::FloatVectorOperations::findMinAndMax (data.data() + first, static_cast<int> (last - first));
                const float top = plot.getCentreY() - std::max (0.0f, span.getEnd()) * scale;
                const float bottom = plot.getCentreY() - std::min (0.0f, span.getStart()) * scale;
                if (bottom > top)
                    waveform.addRectangle (plot.getX() + static_cast<float> (i) * width, top, width, bottom - top);
            }
        }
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
        void loadFavorites()
        {
            savedFolders.clear();
            const auto saved = juce::JSON::parse (prefs.getValue ("favoriteSampleFolders"));
            if (const auto* entries = saved.getArray())
                for (const auto& entry : *entries)
                {
                    const auto dir = entry["folder"].toString(), library = entry["root"].toString();
                    if (!juce::File::isAbsolutePath (dir) || !juce::File::isAbsolutePath (library)) continue;
                    if (dir == library || juce::File (dir).isAChildOf (juce::File (library)))
                        savedFolders.push_back ({ juce::File (dir), juce::File (library), entry["bookmark"].toString() });
                }
        }

        void updateFavorite()
        {
            const bool active = std::ranges::find (savedFolders, folder, &FavoriteFolder::dir) != savedFolders.end();
            favorite.setToggleState (active, juce::dontSendNotification);
            favorite.setTooltip (active ? "Remove folder from favorites" : "Add folder to favorites");
        }

        void toggleFavorite()
        {
            loadFavorites();
            if (!std::erase_if (savedFolders, [this] (const auto& item) { return item.dir == folder; }))
                savedFolders.push_back ({ folder, root, prefs.getValue ("sampleFolderBookmark") });
            juce::Array<juce::var> entries;
            for (const auto& item : savedFolders)
            {
                auto* entry = new juce::DynamicObject();
                entry->setProperty ("folder", item.dir.getFullPathName());
                entry->setProperty ("root", item.library.getFullPathName());
                entry->setProperty ("bookmark", item.bookmark);
                entries.add (juce::var (entry));
            }
            prefs.setValue ("favoriteSampleFolders", juce::JSON::toString (juce::var (entries), true));
            updateFavorite();
            if (favorites.getToggleState()) showFavorites();
        }

        void showFavorites()
        {
            loadFavorites();
            favorites.setToggleState (true, juce::dontSendNotification);
            up.setEnabled (true);
            std::vector<juce::File> dirs;
            for (const auto& item : savedFolders) dirs.push_back (item.dir);
            folders.replace (std::move (dirs));
            message = savedFolders.empty() ? "No favorites yet. Tap the hi-hat beside a folder path to add it."
                                           : "Choose a favorite folder. Tap Favorites again to browse folders.";
            repaint();
        }

        void openFavorite (juce::File dir)
        {
            const auto item = std::ranges::find (savedFolders, dir, &FavoriteFolder::dir);
            if (item == savedFolders.end()) return;
            if (item->library != root)
            {
                auto library = item->library;
                prefs.setValue ("sampleFolderBookmark", item->bookmark);
               #if JUCE_MAC
                const auto restored = access.restoreBookmark (item->bookmark);
                if (restored != juce::File()) library = restored;
               #elif JUCE_IOS
                access.reset();
                const auto restored = IOSFileDrop::sampleFolder (prefs, {}, access);
                if (restored != juce::File()) library = restored;
               #endif
                if (library != item->library)
                    dir = dir == item->library ? library : library.getChildFile (dir.getRelativePathFrom (item->library));
                root = library;
                prefs.setValue ("sampleRoot", root.getFullPathName());
            }
            navigate (dir);
        }

        void parentFolder()
        {
            if (favorites.getToggleState()) navigate (folder);
            else if (folder != root) navigate (folder.getParentDirectory());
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
            favorites.setToggleState (false, juce::dontSendNotification);
            updateFavorite();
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
                const bool available = dir.isDirectory();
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
                juce::MessageManager::callAsync ([safe, id, available, children = std::move (dirs), hits = std::move (audio)] () mutable
                {
                    if (!safe || id != safe->scan) return;
                    safe->allFiles = std::move (hits);
                    safe->filter();
                    if (safe->favorites.getToggleState()) return;
                    safe->folders.replace (std::move (children));
                    const auto& visible = safe->folders.entries;
                    const auto it = std::find (visible.begin(), visible.end(), safe->folder);
                    if (it != visible.end()) safe->folders.list.selectRow (static_cast<int> (it - visible.begin()));
                    if (!available) safe->message = "Folder unavailable. Reconnect the drive or use Choose Folder to restore access.";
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
            if (!favorites.getToggleState() && selected == juce::File() && !use.isEnabled())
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
            if (!commitWhenReady) updateWaveform();
            if (!controller.processor.setTrackSample (track, epoch, candidate, true)) { close(); return; }
            use.setEnabled (true);
            replay.setEnabled (true);
            if (!commitWhenReady && isVisible() && autoPlay.getToggleState()) audition();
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
