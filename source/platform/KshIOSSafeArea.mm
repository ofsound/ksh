#include "KshIOSSafeArea.h"

#import <UIKit/UIKit.h>

static juce::Rectangle<float> layoutFrame (const juce::Component& editor, bool keyboard)
{
    const auto localBounds = editor.getLocalBounds().toFloat();
    auto* peer = editor.getPeer();
    if (peer == nullptr)
        return keyboard ? juce::Rectangle<float>() : localBounds;

    UIView* view = (__bridge UIView*) peer->getNativeHandle();
    if (view.window == nil)
        return keyboard ? juce::Rectangle<float>() : localBounds;

    UILayoutGuide* guide = view.safeAreaLayoutGuide;
    if (keyboard)
    {
        UIKeyboardLayoutGuide* keys = view.keyboardLayoutGuide;
        if (!keys.followsUndockedKeyboard)
            keys.followsUndockedKeyboard = YES;
        guide = keys;
    }
    // A hidden keyboard guide still includes the bottom safe-area inset.
    const auto frame = CGRectIntersection (guide.layoutFrame, view.safeAreaLayoutGuide.layoutFrame);
    if (CGRectIsEmpty (frame)) return {};
    const auto origin = view.bounds.origin;
    const juce::Rectangle<float> peerFrame (static_cast<float> (frame.origin.x - origin.x),
                                           static_cast<float> (frame.origin.y - origin.y),
                                           static_cast<float> (frame.size.width),
                                           static_cast<float> (frame.size.height));
    const auto& peerComponent = peer->getComponent();
    const auto editorFrame = editor.getLocalArea (&peerComponent, peerFrame / peerComponent.getDesktopScaleFactor());
    return localBounds.getIntersection (editorFrame);
}

juce::Rectangle<float> ksh::iosSafeArea (const juce::Component& editor)
{
    return layoutFrame (editor, false);
}

juce::Rectangle<float> ksh::iosKeyboardFrame (const juce::Component& editor)
{
    return layoutFrame (editor, true);
}
