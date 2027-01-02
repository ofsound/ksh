#include <juce_audio_plugin_client/detail/juce_CheckSettingMacros.h>
#include <juce_audio_plugin_client/detail/juce_IncludeSystemHeaders.h>
#include "StandalonePreferences.h"
#include "StandaloneAudioSession.h"
#include "StandaloneRecovery.h"
#include "StandaloneMidiRouting.h"
#if JUCE_MAC
 #include "../source/PluginEditor.h"
#endif
#include "../source/ui/KshFooterMenu.h"
#if defined (KSH_STANDALONE_LINK)
 #include "StandaloneLink.h"
#endif
#include <juce_audio_plugin_client/detail/juce_IncludeModuleHeaders.h>
#include <juce_audio_plugin_client/detail/juce_PluginUtilities.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

#if JUCE_IOS
void kshDeferIPhoneEdgeGestures (void* nativeView);
#endif
#if defined (KSH_IPAD_SYSTEM_OVERLAYS)
extern "C" void kshHideIPadSystemOverlays (const void* nativeView);
#endif

namespace juce
{
namespace
{
constexpr auto virtualMidiOutputName = "KSH Output";
constexpr auto preferredMidiOutputSetting = "kshPreferredMidiOutput";
constexpr auto midiThruSetting = "kshMidiThru";
#if JUCE_IOS
constexpr auto networkMidiOutputName = "Network Session";
constexpr auto networkMidiOutputSetting = "kshNetworkMidiOutput";
#endif

}

class KshStandalonePluginHolder final : public StandalonePluginHolder,
                                        private ChangeListener,
                                        private MidiInputCallback
{
public:
    KshStandalonePluginHolder (PropertySet* settingsToUse,
                               bool takeOwnershipOfSettings,
                               const String& preferredDefaultDeviceName,
                               const AudioDeviceManager::AudioDeviceSetup* preferredSetupOptions,
                               const Array<PluginInOuts>& channels,
                               bool shouldAutoOpenMidiDevices)
        : StandalonePluginHolder (settingsToUse,
                                  takeOwnershipOfSettings,
                                  preferredDefaultDeviceName,
                                  preferredSetupOptions,
                                  channels,
                                  false),
          autoOpenExternalMidiDevices (shouldAutoOpenMidiDevices)
    {
        if (settingsToUse != nullptr)
            if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
            {
                ksh::restoreStandaloneUiScale (*plugin, *settingsToUse);
                ksh::restoreStandaloneProjectFile (*plugin, *settingsToUse);
                if (auto* properties = dynamic_cast<PropertiesFile*> (settingsToUse))
                {
                    recovery = std::make_unique<ksh::StandaloneRecovery> (*plugin, properties->getFile().getSiblingFile ("KSH Recovery"));
                    recovery->onWriteFailure = []
                    {
                        AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Session recovery",
                            "KSH could not update the recovery copy. Check free space and save your project manually.");
                    };
                    recoveryStatus = recovery->start();
                }
            }

        // Replace JUCE's auto-open-all timer: it would open our own virtual output
        // as an input and echo every emitted note back into the processor.
        deviceManager.removeMidiInputDeviceCallback ({}, &player);
        createVirtualMidiOutput();
        observedMidiOutput = deviceManager.getDefaultMidiOutputIdentifier();
        preferredMidiOutput = observedMidiOutput;
        if (settingsToUse != nullptr)
        {
            if (preferredMidiOutput.isEmpty())
                if (const auto setup = settingsToUse->getXmlValue ("audioSetup"))
                    preferredMidiOutput = setup->getStringAttribute ("defaultMidiOutputDevice");
            preferredMidiOutput = settingsToUse->getValue (preferredMidiOutputSetting, preferredMidiOutput);
            settingsToUse->setValue (preferredMidiOutputSetting, preferredMidiOutput);
        }
       #if JUCE_IOS
        networkOutputSelected = settingsToUse != nullptr && settingsToUse->getBoolValue (networkMidiOutputSetting);
       #endif
        updateMidiOutput();
        if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
        {
            plugin->setTimestampedStandaloneMidiInput (true);
            plugin->setStandaloneMidiThru (settings != nullptr && settings->getBoolValue (midiThruSetting));
        }
        refreshMidiInputs();
        deviceManager.addMidiInputDeviceCallback ({}, this);
        deviceManager.addChangeListener (this);
        midiDeviceChanges = MidiDeviceListConnection::make ([this]
        {
            refreshMidiInputs();
            updateMidiOutput();
        });
       #if defined (KSH_STANDALONE_LINK)
        if (ksh::StandaloneCoreMidiOutput::isAvailable())
            if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
                link = ksh::StandaloneLink::create (plugin->getStandaloneTempoBpm(), settings);
        updateLinkOutputLatency (deviceManager.getCurrentAudioDevice());
       #endif
        installStandaloneServices();
       #if JUCE_IOS
        sessionObserver = ksh::observeSession ([weak = WeakReference<KshStandalonePluginHolder> (this)] (auto event)
        {
            if (weak != nullptr) weak->handleAudioSession (event);
        });
       #endif
    }

    void stateSaved()
    {
        if (recovery) recovery->persisted();
    }

    void reportRecovery (Component* parent)
    {
        using Status = ksh::StandaloneRecovery::Startup;
        if (recoveryStatus == Status::normal) return;
        const bool restored = recoveryStatus == Status::recovered;
        AlertWindow::showMessageBoxAsync (restored ? MessageBoxIconType::InfoIcon : MessageBoxIconType::WarningIcon,
            restored ? "Recovered unsaved changes" : "Session recovery",
            restored ? "KSH reopened a recovery copy. Use Save As to keep it. Your original file is unchanged."
                     : recoveryStatus == Status::unreadable ? "A recovery copy could not be opened. It was kept in KSH Recovery."
                                                            : "Automatic recovery is unavailable. Save your project regularly.",
            {}, parent);
    }

    ~KshStandalonePluginHolder() override
    {
        recovery.reset();
       #if JUCE_IOS
        sessionObserver.reset();
       #endif
        detachMidiOutput();
        clearStandaloneServices();
        masterReference.clear();
        midiDeviceChanges.reset();
        deviceManager.removeChangeListener (this);
        deviceManager.removeMidiInputDeviceCallback ({}, this);
        player.setMidiOutput (nullptr);
       #if JUCE_IOS
        networkForwarder.stop();
       #endif

        if (virtualMidiOutput != nullptr)
            virtualMidiOutput->stopBackgroundThread();
    }

    void createPlugin() override
    {
        StandalonePluginHolder::createPlugin();
        installStandaloneServices();
    }

    void deletePlugin() override
    {
        recovery.reset();
        clearStandaloneServices();
        StandalonePluginHolder::deletePlugin();
    }

#if defined (KSH_STANDALONE_LINK)
    void setLinkForeground (bool foreground)
    {
        if (link != nullptr)
            link->setForeground (foreground);
    }
#endif

private:
   #if JUCE_IOS || defined (KSH_STANDALONE_LINK)
    void audioDeviceAboutToStart (AudioIODevice* device) override
    {
        emptyBuffer.setSize (device->getActiveInputChannels().countNumberOfSetBits(), device->getCurrentBufferSizeSamples());
        emptyBuffer.clear();
        player.audioDeviceAboutToStart (device);
        player.setMidiOutput (nullptr);
       #if defined (KSH_STANDALONE_LINK)
        updateLinkOutputLatency (device);
       #endif
    }
   #endif

   #if JUCE_IOS
    using Action = ksh::AudioSessionRecovery::Action;
    ksh::AudioSessionRecovery session;
    std::shared_ptr<void> sessionObserver;
    unsigned checkGeneration = 0;

    void handleAudioSession (ksh::SessionEvent event)
    {
        using Event = ksh::SessionEvent;
        if (event == Event::interrupted || event == Event::lost || event == Event::disconnected)
            if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
                plugin->stopForAudioInterruption();
        recoverAudio (session.event (event));
    }

    void recoverAudio (Action action, bool retry = false)
    {
        const auto generation = ++checkGeneration;
        if (action == Action::none) return;
        if (!retry) session.retries = 2;
        if (action == Action::reopen)
        {
            deviceManager.closeAudioDevice();
            const auto setup = deviceManager.getAudioDeviceSetup();
            if (setup.outputDeviceName.isNotEmpty() || setup.inputDeviceName.isNotEmpty())
                deviceManager.restartLastAudioDevice();
            else
                deviceManager.initialiseWithDefaultDevices (0, 2);
        }
        auto* plugin = dynamic_cast<PluginProcessor*> (processor.get());
        if (plugin == nullptr) return;
        const auto before = plugin->audioBlockCount();
        juce::Timer::callAfterDelay (retry ? 1500 : 600, [weak = WeakReference<KshStandalonePluginHolder> (this), generation, before]
        {
            if (weak == nullptr || generation != weak->checkGeneration) return;
            auto* current = dynamic_cast<PluginProcessor*> (weak->processor.get());
            if (current != nullptr && weak->session.shouldRetry (current->audioBlockCount() != before))
                weak->recoverAudio (Action::reopen, true);
        });
    }

public:
    void setAudioForeground (bool active)
    {
        if (active)
        {
            recoverAudio (session.resume (deviceManager.getCurrentAudioDevice() != nullptr));
            return;
        }
        session.foreground = false;
        ++checkGeneration;
        if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()); plugin != nullptr && !plugin->needsBackgroundAudio())
            deviceManager.closeAudioDevice();
    }
private:
   #endif

   #if defined (KSH_STANDALONE_LINK)
    void updateLinkOutputLatency (AudioIODevice* device)
    {
        if (link != nullptr && device != nullptr && device->getCurrentSampleRate() > 0.0)
            link->setOutputLatency (device->getOutputLatencyInSamples() / device->getCurrentSampleRate());
    }
   #endif

    void installStandaloneServices()
    {
        if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
        {
           #if JUCE_MAC
            plugin->showStandaloneAudioSettings = [this] { showAudioSettingsDialog(); };
            plugin->chooseMidiDestination = [this] (const String& identifier) { selectMidiOutput (identifier, false); };
            plugin->changeMidiThru = [this, plugin] (bool enabled)
            {
                plugin->setStandaloneMidiThru (enabled);
                if (settings != nullptr)
                    settings->setValue (midiThruSetting, enabled);
            };
           #endif
            plugin->setTimestampedStandaloneMidiInput (true);
           #if defined (KSH_STANDALONE_LINK)
            if (link != nullptr)
            {
                plugin->setStandaloneSync (link.get());
               #if JUCE_IOS
                plugin->showLinkSettings = [this] (Component& anchor) { link->openSettings (anchor); };
               #else
                plugin->linkControls = link.get();
               #endif
            }
           #endif
           #if JUCE_IOS || defined (KSH_STANDALONE_LINK)
            updateMidiOutput();
           #endif
            plugin->showStandaloneMidiOutputMenu = [this] (Component& target) { showMidiOutputMenu (target); };
            plugin->standaloneMidiMenuItems = [this] (Component& target) { return midiOutputItems (target, false); };
            plugin->standaloneMidiOutputName = [this]
            {
               #if JUCE_IOS
                if (networkOutputSelected)
                    return String (networkMidiOutputName);
               #endif
                return activeMidiOutput.name.isNotEmpty() ? activeMidiOutput.name : String ("Unavailable");
            };
        }
    }

    void clearStandaloneServices()
    {
        if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
        {
            plugin->setStandaloneMidiOutput (nullptr);
            plugin->setStandaloneSync (nullptr);
            plugin->showStandaloneMidiOutputMenu = {};
            plugin->standaloneMidiMenuItems = {};
            plugin->showStandaloneAudioSettings = {};
            plugin->showLinkSettings = {};
            plugin->linkControls = nullptr;
            plugin->chooseMidiDestination = {};
            plugin->changeMidiThru = {};
            plugin->standaloneMidiOutputName = {};
        }
    }

    PopupMenu midiOutputItems (Component& target, [[maybe_unused]] bool popup)
    {
        auto destinations = MidiOutput::getAvailableDevices();
        auto localSelected = true;
       #if JUCE_IOS
        const auto network = ksh::getStandaloneNetworkMidiDestination();
        destinations = ksh::withoutStandaloneNetworkDestination (std::move (destinations), network.identifier);
        localSelected = !networkOutputSelected;
       #endif
        const WeakReference<KshStandalonePluginHolder> weak (this);
        const auto select = [weak] (String identifier, bool useNetwork)
        {
            if (weak != nullptr)
                weak->selectMidiOutput (identifier, useNetwork);
        };

        PopupMenu menu;
        menu.setLookAndFeel (&target.getLookAndFeel());
        menu.addSectionHeader ("MIDI output destination");
        menu.addItem (virtualMidiOutputName, virtualMidiOutput != nullptr,
                      localSelected && activeMidiOutput == virtualOutputInfo, [select] { select ({}, false); });
       #if JUCE_IOS
        menu.addItem (networkMidiOutputName, virtualMidiOutput != nullptr, networkOutputSelected, [select] { select ({}, true); });
       #endif
        for (const auto& destination : destinations)
            menu.addItem (destination.name, true, localSelected && destination.identifier == activeMidiOutput.identifier,
                          [select, identifier = destination.identifier] { select (identifier, false); });
        if (destinations.isEmpty())
            menu.addItem ("No connected MIDI destinations", false, false, [] {});

        menu.addSeparator();
        menu.addSectionHeader ("MIDI routing");
        if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
            menu.addItem ("MIDI Thru (echo input to output)", true, plugin->isStandaloneMidiThruEnabled(), [weak]
            {
                if (weak != nullptr)
                    if (auto* current = dynamic_cast<PluginProcessor*> (weak->processor.get()))
                    {
                        const bool enabled = !current->isStandaloneMidiThruEnabled();
                        current->setStandaloneMidiThru (enabled);
                        if (weak->settings != nullptr)
                            weak->settings->setValue (midiThruSetting, enabled);
                    }
            });
       #if JUCE_IOS
        const Component::SafePointer<Component> menuTarget (&target);
        menu.addItem (String::fromUTF8 ("Connect Bluetooth MIDI…"), BluetoothMidiDevicePairingDialogue::isAvailable(), false,
                      [weak, menuTarget, popup]
        {
            if (weak == nullptr)
                return;
            const bool opened = BluetoothMidiDevicePairingDialogue::open (ModalCallbackFunction::create ([weak, menuTarget, popup] (int)
            {
                if (popup && weak != nullptr && menuTarget != nullptr && menuTarget->isShowing())
                    weak->showMidiOutputMenu (*menuTarget);
            }));
            if (!opened)
                AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "Bluetooth MIDI",
                                                 "Could not open the Bluetooth MIDI device picker.");
        });
       #endif
        return menu;
    }

    void showMidiOutputMenu (Component& target)
    {
        auto menu = midiOutputItems (target, true);
       #if JUCE_IOS
        constexpr bool consumeOutsideClick = true;
       #else
        constexpr bool consumeOutsideClick = false;
       #endif
        ksh::ui::showAnchoredPopup (menu, ksh::ui::footerMenuOptions (target), [] (int) {}, consumeOutsideClick);
    }

    void selectMidiOutput (const String& identifier, [[maybe_unused]] bool network)
    {
        detachMidiOutput();
       #if JUCE_IOS
        networkForwarder.stop();
        networkOutputSelected = network;
        if (settings != nullptr)
            settings->setValue (networkMidiOutputSetting, network);
       #endif
        rememberMidiOutput (identifier);
        updateMidiOutput();
       #if JUCE_IOS
        refreshMidiInputs();
       #endif
        saveAudioDeviceState();
        if (identifier.isNotEmpty() && activeMidiOutput.identifier != identifier)
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "MIDI output",
                                              "Could not open that MIDI destination. Using KSH Output instead.");
       #if JUCE_IOS
        if (network && !networkForwarder.isActive())
            AlertWindow::showMessageBoxAsync (MessageBoxIconType::WarningIcon, "MIDI output",
                                              "Could not connect to the Network Session. KSH will keep trying while it is selected, and KSH Output stays available.\n\n"
                                                  + networkForwardingError);
       #endif
    }

    void handleIncomingMidiMessage (MidiInput* input, const MidiMessage& message) override
    {
        // A settings change can enable a source before its message-thread device
        // notification arrives. Block self-feedback here as well as in discovery.
        if (input == nullptr || ksh::isStandaloneMidiOutputSource (input->getDeviceInfo(), virtualOutputInfo))
            return;
        player.handleIncomingMidiMessage (input, message);
        if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
            plugin->captureStandaloneMidiInput (message);
    }

    void changeListenerCallback (ChangeBroadcaster*) override
    {
       #if defined (KSH_STANDALONE_LINK)
        updateLinkOutputLatency (deviceManager.getCurrentAudioDevice());
       #endif
        refreshMidiInputs();
        updateMidiOutput();
    }

    void refreshMidiInputs()
    {
        auto available = MidiInput::getAvailableDevices();
       #if JUCE_IOS
        if (!networkOutputSelected)
        {
            const auto networkSource = ksh::getStandaloneNetworkMidiSourceIdentifier();
            if (networkSource.isNotEmpty())
            {
                if (deviceManager.isMidiInputDeviceEnabled (networkSource))
                    deviceManager.setMidiInputDeviceEnabled (networkSource, false);
                available.removeIf ([&] (const auto& input) { return input.identifier == networkSource; });
            }
        }
       #endif
        ksh::updateStandaloneMidiInputs (available, lastMidiDevices,
                                         virtualOutputInfo, autoOpenExternalMidiDevices,
                                         [this] (const String& identifier, bool enabled)
                                         {
                                             if (deviceManager.isMidiInputDeviceEnabled (identifier) != enabled)
                                                 deviceManager.setMidiInputDeviceEnabled (identifier, enabled);
                                         });
    }

    void createVirtualMidiOutput()
    {
        virtualMidiOutput = MidiOutput::createNewDevice (virtualMidiOutputName);

        if (virtualMidiOutput != nullptr)
        {
            virtualOutputInfo = virtualMidiOutput->getDeviceInfo();
           #if ! JUCE_IOS
            virtualMidiOutput->startBackgroundThread();
           #endif
        }
    }

    void rememberMidiOutput (const String& identifier)
    {
        preferredMidiOutput = identifier;
        if (settings != nullptr)
            settings->setValue (preferredMidiOutputSetting, preferredMidiOutput);
    }

    void detachMidiOutput()
    {
        player.setMidiOutput (nullptr);
       #if JUCE_IOS || defined (KSH_STANDALONE_LINK)
        if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
            plugin->setStandaloneMidiOutput (nullptr);
       #endif
        if (auto* output = std::exchange (bufferedMidiOutput, nullptr))
        {
            output->clearAllPendingMessages();
            for (int channel = 1; channel <= 16; ++channel)
            {
                output->sendMessageNow (MidiMessage::controllerEvent (channel, 64, 0));
                output->sendMessageNow (MidiMessage::allNotesOff (channel));
            }
        }
    }

    void updateMidiOutput()
    {
        if (updatingMidiOutput)
            return;
        const ScopedValueSetter<bool> updating (updatingMidiOutput, true);

        const auto managerSelection = deviceManager.getDefaultMidiOutputIdentifier();
        // The JUCE audio settings dialog can also change the selected device.
        if (managerSelection != observedMidiOutput)
        {
            rememberMidiOutput (managerSelection);
           #if JUCE_IOS
            if (managerSelection.isNotEmpty() && networkOutputSelected)
            {
                networkForwarder.stop();
                networkOutputSelected = false;
                if (settings != nullptr)
                    settings->setValue (networkMidiOutputSetting, false);
            }
           #endif
        }

        auto destinations = MidiOutput::getAvailableDevices();
       #if JUCE_IOS
        const auto network = ksh::getStandaloneNetworkMidiDestination();
        destinations = ksh::withoutStandaloneNetworkDestination (std::move (destinations), network.identifier);
        const auto availableId = networkOutputSelected ? String() : ksh::availableStandaloneMidiOutput (destinations, preferredMidiOutput);
       #else
        const auto availableId = ksh::availableStandaloneMidiOutput (destinations, preferredMidiOutput);
       #if JUCE_MAC
        // Publish the actual route after opening the port, including fallback
        // to the virtual output. Device notifications also run this path.
        const ScopeGuard publishDestinations { [this, &destinations]
        {
            if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
            {
                auto& outputs = plugin->midiDestinations;
                outputs.clear();
                outputs.push_back ({ virtualMidiOutputName, {}, virtualMidiOutput != nullptr,
                                     virtualMidiOutput != nullptr && activeMidiOutput == virtualOutputInfo });
                for (const auto& port : destinations)
                    outputs.push_back ({ port.name, port.identifier, true, port.identifier == activeMidiOutput.identifier });
            }
        } };
       #endif
       #endif
        if (availableId != managerSelection)
        {
            detachMidiOutput();
            deviceManager.setDefaultMidiOutputDevice (availableId);
        }
        observedMidiOutput = deviceManager.getDefaultMidiOutputIdentifier();
        auto* selected = deviceManager.getDefaultMidiOutput();
        auto* output = selected != nullptr ? selected : virtualMidiOutput.get();
        activeMidiOutput = {};

       #if JUCE_IOS || defined (KSH_STANDALONE_LINK)
        if (auto* plugin = dynamic_cast<PluginProcessor*> (processor.get()))
        {
            if (ksh::StandaloneCoreMidiOutput::isAvailable())
            {
                const auto attach = [this, plugin] (MidiOutput* candidate, bool virtualSource)
                {
                    if (candidate == nullptr)
                        return false;
                    const auto info = candidate->getDeviceInfo();
                    if (!nativeMidiOutput.matches (info, virtualSource))
                    {
                        detachMidiOutput();
                        if (nativeMidiOutput.open (info, virtualSource).isNotEmpty())
                            return false;
                    }
                    plugin->setStandaloneMidiOutput (&nativeMidiOutput);
                    activeMidiOutput = info;
                    return true;
                };
                if (attach (output, selected == nullptr) || (selected != nullptr && attach (virtualMidiOutput.get(), true)))
                {
                    updateNetworkForwarding();
                    return;
                }
                output = virtualMidiOutput.get();
            }
        }
       #endif
        if (output != bufferedMidiOutput)
            detachMidiOutput();
        if (output != nullptr && !output->isBackgroundThreadRunning())
            output->startBackgroundThread();
        bufferedMidiOutput = output;
        player.setMidiOutput (output);
        if (output != nullptr)
            activeMidiOutput = output->getDeviceInfo();
        updateNetworkForwarding();
    }

    void updateNetworkForwarding()
    {
       #if JUCE_IOS
        // The network route plays into KSH Output, which the forwarder relays.
        if (!networkOutputSelected || networkForwarder.isActive())
            return;
        if (virtualMidiOutput == nullptr)
            networkForwardingError = "KSH Output is unavailable";
        else if (deviceManager.getDefaultMidiOutput() != nullptr)
            networkForwardingError = "Another MIDI output is open";
        else
            networkForwardingError = networkForwarder.start (virtualOutputInfo);
       #endif
    }

    std::unique_ptr<MidiOutput> virtualMidiOutput;
    MidiDeviceInfo virtualOutputInfo { virtualMidiOutputName, {} };
    MidiDeviceInfo activeMidiOutput;
    String preferredMidiOutput, observedMidiOutput;
    MidiOutput* bufferedMidiOutput = nullptr;
    bool updatingMidiOutput = false;
    MidiDeviceListConnection midiDeviceChanges;
    const bool autoOpenExternalMidiDevices;
   #if defined (KSH_STANDALONE_LINK)
    std::unique_ptr<ksh::StandaloneLink> link;
   #endif
   #if JUCE_IOS || defined (KSH_STANDALONE_LINK)
    ksh::StandaloneCoreMidiOutput nativeMidiOutput;
   #endif
   #if JUCE_IOS
    ksh::StandaloneNetworkMidiForwarder networkForwarder;
    bool networkOutputSelected = false;
    String networkForwardingError;
   #endif
    std::unique_ptr<ksh::StandaloneRecovery> recovery;
    ksh::StandaloneRecovery::Startup recoveryStatus = ksh::StandaloneRecovery::Startup::normal;
    JUCE_DECLARE_WEAK_REFERENCEABLE (KshStandalonePluginHolder)
};

class KshStandaloneApp final : public JUCEApplication
#if JUCE_MAC
                             , private MenuBarModel
#endif
{
public:
    KshStandaloneApp()
    {
        PropertiesFile::Options options;

        options.applicationName = CharPointer_UTF8 (JucePlugin_Name);
        options.filenameSuffix = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName = "~/.config";
       #else
        options.folderName = "";
       #endif

        appProperties.setStorageParameters (options);
    }

    const String getApplicationName() override
    {
        return CharPointer_UTF8 (JucePlugin_Name);
    }

    const String getApplicationVersion() override
    {
        return JucePlugin_VersionString;
    }

    bool moreThanOneInstanceAllowed() override
    {
        return true;
    }

    void anotherInstanceStarted ([[maybe_unused]] const String& commandLine) override
    {
       #if JUCE_MAC
        const auto paths = StringArray::fromTokens (commandLine, true);
        if (paths.size() != 1)
            return;
        const auto path = paths[0].unquoted();
        if (!File::isAbsolutePath (path))
            return;
        const File file (path);
        if (file.hasFileExtension ("kshproject"))
        {
            pendingProject = file;
            openPendingProject();
        }
       #endif
    }

    StandaloneFilterWindow* createWindow()
    {
        if (Desktop::getInstance().getDisplays().displays.isEmpty())
        {
            jassertfalse;
            return nullptr;
        }

        auto* window = new StandaloneFilterWindow (
            getApplicationName(),
            LookAndFeel::getDefaultLookAndFeel().findColour (ResizableWindow::backgroundColourId),
            createPluginHolder());
       #if JUCE_MAC
        // JUCE keeps Options as a child even with native window chrome.
        for (auto* child : window->getChildren())
            if (auto* button = dynamic_cast<TextButton*> (child); button != nullptr && button->getButtonText() == "Options")
                button->setVisible (false);
        const auto contentSize = window->getContentComponent()->getLocalBounds();
        window->setUsingNativeTitleBar (true);
        window->setContentComponentSize (contentSize.getWidth(), contentSize.getHeight());
       #endif
        return window;
    }

    std::unique_ptr<StandalonePluginHolder> createPluginHolder()
    {
        constexpr auto autoOpenMidiDevices =
       #if (JUCE_ANDROID || JUCE_IOS) && ! JUCE_DONT_AUTO_OPEN_MIDI_DEVICES_ON_MOBILE
                true;
       #else
                false;
       #endif

       #ifdef JucePlugin_PreferredChannelConfigurations
        constexpr StandalonePluginHolder::PluginInOuts channels[] { JucePlugin_PreferredChannelConfigurations };
        const Array<StandalonePluginHolder::PluginInOuts> channelConfig (channels, numElementsInArray (channels));
       #else
        const Array<StandalonePluginHolder::PluginInOuts> channelConfig;
       #endif

        return std::make_unique<KshStandalonePluginHolder> (appProperties.getUserSettings(),
                                                            false,
                                                            String {},
                                                            nullptr,
                                                            channelConfig,
                                                            autoOpenMidiDevices);
    }

    void initialise ([[maybe_unused]] const String& commandLine) override
    {
       #if JUCE_IOS
        if (SystemStats::getDeviceDescription().startsWithIgnoreCase ("iPhone"))
            Desktop::getInstance().setOrientationsEnabled (Desktop::upright | Desktop::rotatedClockwise | Desktop::rotatedAntiClockwise);
       #endif
        mainWindow = rawToUniquePtr (createWindow());

        if (mainWindow != nullptr)
        {
           #if JUCE_MAC
            menuCommands.setFirstCommandTarget (this);
            menuCommands.registerAllCommandsForTarget (this);
            PopupMenu applicationMenu;
            applicationMenu.addCommandItem (&menuCommands, audioSettingsCommand);
            MenuBarModel::setMacMainMenu (this, &applicationMenu);
           #endif
           #if JUCE_STANDALONE_FILTER_WINDOW_USE_KIOSK_MODE
            Desktop::getInstance().setKioskModeComponent (mainWindow.get(), false);
           #endif

            mainWindow->setVisible (true);
            if (auto* holder = dynamic_cast<KshStandalonePluginHolder*> (mainWindow->getPluginHolder()))
                holder->reportRecovery (mainWindow.get());
           #if JUCE_MAC
            if (pendingProject == File())
                anotherInstanceStarted (commandLine);
            else
                openPendingProject();
           #endif
           #if JUCE_IOS
            updateFullscreenSystemGestures();
           #endif
        }
        else
        {
            pluginHolder = createPluginHolder();
        }
    }

    void shutdown() override
    {
       #if JUCE_MAC
        MenuBarModel::setMacMainMenu (nullptr);
       #endif
        saveCurrentPluginState();
        pluginHolder = nullptr;
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

   #if JUCE_IOS
    void resumed() override
    {
        setAudioForeground (true);
       #if defined (KSH_STANDALONE_LINK)
        setLinkForeground (true);
       #endif
        updateFullscreenSystemGestures();
    }

    void suspended() override
    {
        setAudioForeground (false);
       #if defined (KSH_STANDALONE_LINK)
        setLinkForeground (false);
       #endif
        // iOS may terminate a backgrounded app without calling shutdown().
        saveCurrentPluginState();
        appProperties.saveIfNeeded();
    }
   #endif

    void systemRequestedQuit() override
    {
        saveCurrentPluginState();

        if (ModalComponentManager::getInstance()->cancelAllModalComponents())
        {
            Timer::callAfterDelay (100, [] {
                if (auto* app = JUCEApplicationBase::getInstance())
                    app->systemRequestedQuit();
            });
        }
        else
        {
            quit();
        }
    }

protected:
    ApplicationProperties appProperties;
    std::unique_ptr<StandaloneFilterWindow> mainWindow;

private:
   #if JUCE_MAC
    static constexpr CommandID audioSettingsCommand = 0x2000;
    static constexpr CommandID saveProjectCommand = 0x2001;
    static constexpr CommandID saveProjectAsCommand = 0x2002;
    ApplicationCommandManager menuCommands;
    File pendingProject;

    void openPendingProject()
    {
        if (pendingProject == File() || mainWindow == nullptr)
            return;
        auto* holder = mainWindow->getPluginHolder();
        if (auto* editor = dynamic_cast<PluginEditor*> (holder->processor->getActiveEditor()))
        {
            const auto file = std::exchange (pendingProject, File());
            editor->filesDropped ({ file.getFullPathName() }, 0, 0);
        }
    }

    StringArray getMenuBarNames() override { return { "File" }; }
    PopupMenu getMenuForIndex (int index, const String&) override
    {
        PopupMenu menu;
        if (index == 0)
        {
            menu.addCommandItem (&menuCommands, saveProjectCommand);
            menu.addCommandItem (&menuCommands, saveProjectAsCommand);
        }
        return menu;
    }
    void menuItemSelected (int, int) override {}

    void getAllCommands (Array<CommandID>& commands) override
    {
        JUCEApplication::getAllCommands (commands);
        commands.add (audioSettingsCommand);
        commands.add (saveProjectCommand);
        commands.add (saveProjectAsCommand);
    }

    void getCommandInfo (CommandID command, ApplicationCommandInfo& info) override
    {
        if (command == audioSettingsCommand)
        {
            info.setInfo ("Audio/MIDI Settings", "Open Audio/MIDI Settings", "Application", 0);
            info.addDefaultKeypress (',', ModifierKeys::commandModifier);
        }
        else if (command == saveProjectCommand)
        {
            info.setInfo ("Save", "Save the current project", "File", 0);
            info.addDefaultKeypress ('s', ModifierKeys::commandModifier);
        }
        else if (command == saveProjectAsCommand)
        {
            info.setInfo ("Save As...", "Save a project under a new name or location", "File", 0);
            info.addDefaultKeypress ('s', ModifierKeys::commandModifier | ModifierKeys::shiftModifier);
        }
        else
            JUCEApplication::getCommandInfo (command, info);
    }

    bool perform (const InvocationInfo& info) override
    {
        if (info.commandID != audioSettingsCommand && info.commandID != saveProjectCommand && info.commandID != saveProjectAsCommand)
            return JUCEApplication::perform (info);

        auto* holder = mainWindow != nullptr ? mainWindow->getPluginHolder() : nullptr;
        if (holder == nullptr)
            return false;
        if (info.commandID == audioSettingsCommand)
        {
            holder->showAudioSettingsDialog();
            return true;
        }
        if (auto* editor = dynamic_cast<PluginEditor*> (holder->processor->getActiveEditor()))
        {
            editor->saveCurrentProject (info.commandID == saveProjectAsCommand);
            return true;
        }
        return false;
    }
   #endif

   #if JUCE_IOS
   #if defined (KSH_STANDALONE_LINK)
    void setLinkForeground (bool foreground)
    {
        auto* holder = mainWindow != nullptr ? mainWindow->getPluginHolder() : pluginHolder.get();
        if (auto* standalone = dynamic_cast<KshStandalonePluginHolder*> (holder))
            standalone->setLinkForeground (foreground);
    }
   #endif

    void setAudioForeground (bool active)
    {
        auto* holder = mainWindow != nullptr ? mainWindow->getPluginHolder() : pluginHolder.get();
        if (auto* standalone = dynamic_cast<KshStandalonePluginHolder*> (holder))
            standalone->setAudioForeground (active);
    }

    void updateFullscreenSystemGestures()
    {
        auto* peer = mainWindow != nullptr ? mainWindow->getPeer() : nullptr;
        auto* nativeView = peer != nullptr ? peer->getNativeHandle() : nullptr;
        if (nativeView == nullptr)
            return;

        kshDeferIPhoneEdgeGestures (nativeView);
       #if defined (KSH_IPAD_SYSTEM_OVERLAYS)
        kshHideIPadSystemOverlays (nativeView);
       #endif
    }
   #endif

    void saveCurrentPluginState()
    {
        const auto saveHolder = [] (StandalonePluginHolder& holder)
        {
            if (holder.settings != nullptr)
                if (auto* plugin = dynamic_cast<PluginProcessor*> (holder.processor.get()))
                {
                    ksh::saveStandaloneUiScale (*plugin, *holder.settings);
                    ksh::saveStandaloneProjectFile (*plugin, *holder.settings);
                }
            holder.savePluginState();
        };
        if (pluginHolder != nullptr)
            saveHolder (*pluginHolder);

        if (mainWindow != nullptr && mainWindow->pluginHolder != nullptr)
            saveHolder (*mainWindow->pluginHolder);

        if (appProperties.saveIfNeeded())
            if (auto* holder = dynamic_cast<KshStandalonePluginHolder*> (mainWindow ? mainWindow->getPluginHolder() : pluginHolder.get()))
                holder->stateSaved();
    }

    std::unique_ptr<StandalonePluginHolder> pluginHolder;
};
} // namespace juce

START_JUCE_APPLICATION (juce::KshStandaloneApp)
