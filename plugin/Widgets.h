#pragma once

#include "Processor.h"
#include "Steps.h"
#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace look
{
inline constexpr int canvasHeight = 790;
inline constexpr float backgroundRed = 12.0f;
inline constexpr float backgroundGreen = 10.0f;
inline constexpr float backgroundBlue = 13.0f;
inline const juce::Colour background { 0xff0c0a0d };
inline const juce::Colour panel { 0xff151217 };
inline const juce::Colour line { 0xff2b2630 };
inline const juce::Colour text { 0xffeee8e1 };
inline const juce::Colour quiet { 0xffa29aa3 };

juce::Colour accentFor (const juce::String& category);
juce::Font font (float size, bool strong = false);
juce::Font title (float size);
}

juce::RangedAudioParameter& knobParameter (Processor&, const juce::String& id);
void setWithGesture (juce::RangedAudioParameter&, float value);
juce::String sourceName (ekaterina::Source);
void styleMenus (juce::LookAndFeel&);
/** The round button that switches an effect, at the top right corner of its card. */
void paintPower (juce::Graphics&, const juce::Component&, bool on, juce::Colour accent);
/** The face of every button that opens a menu. */
void paintMenuButton (juce::Graphics&, const juce::Component&, const juce::String& text, bool quiet, juce::Colour accent);

class Knob final : public juce::Component, public juce::DragAndDropTarget
{
public:
    Knob (Processor&, const juce::String& id, const juce::String& label);

    void setAccent (juce::Colour c);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void followModulation();
    void setDimmed (bool shouldDim);
    /** For names that need the room, in narrow panels. */
    void useSmallName();
    /** Turns the other way round, with its value always under it: for speeds counted in beats. */
    void countInBeats();
    /** Turns the other way round. */
    void turnRound() { dial.reversed = true; }

    bool isInterestedInDragSource (const SourceDetails&) override { return target > 0; }
    void itemDragEnter (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override { setHot (false); }
    void itemDropped (const SourceDetails&) override;
    /** Connects a source, or takes it off when it is already moving this knob. */
    void toggleSource (ekaterina::Source);

private:
    struct Dial final : juce::Slider
    {
        explicit Dial (juce::RangedAudioParameter& p) : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox), parameter (p), steps (Steps::of (p)) {}
        void paint (juce::Graphics&) override {}
        void mouseDown (const juce::MouseEvent&) override;
        /** Stops at the steps. Shift moves freely between them. */
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (! e.mods.isPopupMenu())
                juce::Slider::mouseUp (e);
        }
        void startedDragging() override { turning = true; }
        void stoppedDragging() override { turning = false; }
        void goTo (double step) { setValue (double (steps.values[size_t (juce::jlimit (0, int (steps.values.size()) - 1, juce::roundToInt (step)))]), juce::sendNotificationSync); }

        juce::RangedAudioParameter& parameter;
        Steps steps;
        std::function<void()> menu;
        bool reversed = false;
        juce::Point<float> last;
        double place = 0.0;
        double anchor = 0.0;
        bool turning = false;
        bool leftAnchor = false;
        double free = 0.0;
        double wheel = 0.0;
    };

    float shownPlace (float value) const { return dial.reversed ? 1.0f - parameter.convertTo0to1 (value) : parameter.convertTo0to1 (value); }
    void showMenu();
    void setHot (bool on);

    Processor& owner;
    size_t index = 0;
    size_t target = 0;
    bool routed = false;
    bool hot = false;
    bool dimmed = false;
    float live = 0.0f;
    juce::String movers;
    juce::String offered;

    bool alwaysValue = false;
    float nameSize = 13.5f;
    juce::RangedAudioParameter& parameter;
    juce::String name;
    Dial dial;
    juce::SliderParameterAttachment attachment;
    juce::Colour accent { 0xffe3a869 };
};

/** The sources offered in menus. The rest stay for the songs that already use them. */
bool isEverydaySource (const Processor&, ekaterina::Source);

/** One of several buttons in a row, tied to a stepped parameter or to any other choice. */
class Segments final : public juce::Component
{
public:
    Segments (Processor&, const juce::String& id, int count);
    Segments (const juce::String& title, const juce::StringArray& names, std::function<int()> read, std::function<void (int)> write);

    void refresh();
    void setAccent (juce::Colour c);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::StringArray names;
    std::function<int()> read;
    std::function<void (int)> write;
    int chosen = -1;
    juce::Colour accent { 0xffb79ce0 };
};

class EffectModule final : public juce::Component
{
public:
    enum class Kind { drive, lofi, tape, chorus, echo, space, pump, image, halfTime };

    EffectModule (Processor&, Kind, const juce::String& title, const std::vector<std::pair<juce::String, juce::String>>& controls);
    ~EffectModule() override;

    void setAccent (juce::Colour c);
    void advance (float seconds, float level);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    float value (size_t control) const;
    bool isOn() const;
    bool canSwitch() const { return kind != Kind::image; }
    bool isWide() const { return kind == Kind::halfTime; }
    juce::Rectangle<float> screen() const;
    juce::Path glyph (juce::Rectangle<float> area) const;

    Processor& owner;
    Kind kind;
    juce::String title;
    std::vector<juce::RangedAudioParameter*> parameters;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::unique_ptr<class ChoiceButton> selector;
    float stretch = 0.0f;
    juce::Colour accent { 0xffe3a869 };
    float phase = 0.0f;
    float energy = 0.0f;
    float remembered = 0.0f;
};

/** A text box that takes the computer keyboard only while somebody types in it. */
class TypingField final : public juce::TextEditor
{
public:
    TypingField() { setWantsKeyboardFocus (false); }

    void beginTyping();
    void endTyping();
    void mouseDown (const juce::MouseEvent&) override;
    void focusLost (FocusChangeType) override;
};

class Browser final : public juce::Component
{
public:
    explicit Browser (Processor&);

    void refresh();
    void setAccent (juce::Colour c);
    void setDropping (bool on);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void resized() override;
    void setCategory (const juce::String& name);
    void setQuery (const juce::String& text) { search.setText (text); }
    const juce::String& shownCategory() const { return category; }
    /** The families, then the player's own sounds and the saved ones. */
    static juce::StringArray tabs();
    /** Where each tab is drawn and clicked: four to a row, so the words keep their size. */
    juce::Rectangle<int> tabCell (int index) const;

private:
    static constexpr int searchHeight = 38;
    static constexpr int tabColumns = 4;
    static constexpr int tabHeight = 38;
    static constexpr int tabsHeight = searchHeight + 2 * tabHeight + 8;
    static constexpr int rowHeight = 44;

    std::vector<const Processor::Preset*> rows() const;
    juce::Rectangle<int> dropArea() const;
    int rowAt (juce::Point<int>) const;
    void clampScroll();

    Processor& owner;
    TypingField search;
    juce::String category { "Keys" };
    juce::String shown;
    int version = -1;
    int hovered = -1;
    float scroll = 0.0f;
    bool dropping = false;
    juce::Colour accent { 0xffe3a869 };
};

class Keyboard final : public juce::MidiKeyboardComponent
{
public:
    explicit Keyboard (Processor&);

    void setAccent (juce::Colour c);
    void followHost();
    /** Lets the computer keys play, laid out as FL Studio's own piano layout. Only the app needs it: inside a host, the host plays. */
    void playFromComputerKeys();
    /** Brings the computer keys back to the piano unless somebody is typing in a text box. */
    void takeComputerKeys();
    void followComputerKeys (const std::function<bool (const juce::KeyPress&)>& isDown);
    bool keyStateChanged (bool isKeyDown) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusLost (FocusChangeType) override;

private:
    void drawWhiteNote (int, juce::Graphics&, juce::Rectangle<float>, bool, bool, juce::Colour, juce::Colour) override;
    void drawBlackNote (int, juce::Graphics&, juce::Rectangle<float>, bool, bool, juce::Colour) override;

    Processor& owner;
    std::array<bool, 128> lit {};
    std::array<bool, 128> held {};
    bool computerKeys = false;
    juce::Colour accent { 0xffe3a869 };
};

class TextButton final : public juce::Component
{
public:
    TextButton (const juce::String& label, std::function<void()> action);

    void setOn (bool shouldBeOn, juce::Colour c);
    void setLabel (const juce::String& text);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { action(); }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    juce::String label;
    std::function<void()> action;
    bool on = false;
    juce::Colour accent { 0xffe3a869 };
};

class ArrowButton final : public juce::Component
{
public:
    enum class Shape { step, turn };
    ArrowButton (bool pointsRight, std::function<void()> action, Shape shape = Shape::step);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { action(); }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    bool right;
    Shape shape;
    std::function<void()> action;
};

class LevelSlider final : public juce::Component
{
public:
    explicit LevelSlider (Processor&);

    void setLevel (float peak, juce::Colour c);
    void paint (juce::Graphics&) override;
    void resized() override { slider.setBounds (getLocalBounds()); }

private:
    struct Bar final : juce::Slider
    {
        Bar() : juce::Slider (juce::Slider::LinearHorizontal, juce::Slider::NoTextBox) {}
        void paint (juce::Graphics&) override {}
        double snapValue (double value, DragMode mode) override { return mode == notDragging || juce::ModifierKeys::currentModifiers.isShiftDown() ? value : std::round (value); }
    };

    juce::RangedAudioParameter& parameter;
    Bar slider;
    juce::SliderParameterAttachment attachment;
    juce::Colour accent { 0xffe3a869 };
    float level = 0.0f;
};

class ChoiceButton final : public juce::Component
{
public:
    ChoiceButton (Processor&, const juce::String& id, int choices, const juce::String& prefix = {});

    void setAccent (juce::Colour c) { accent = c; }
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    std::function<bool (int)> allowed;
    std::function<bool (int)> listed;
    juce::String whenOff;
    /** Another menu under the values, with its own numbers from `firstExtra`. It names what is chosen in it, or nothing. */
    static constexpr int firstExtra = 1000;
    std::function<juce::String()> extraName;
    std::function<void (juce::PopupMenu&)> addExtras;
    std::function<void (int)> chooseExtra;

private:
    juce::RangedAudioParameter& parameter;
    int choices;
    juce::String prefix;
    juce::String shown;
    juce::Colour accent { 0xffe3a869 };
};

/** Opens a menu of actions. It looks like the menus that choose a value. */
class MenuButton final : public juce::Component
{
public:
    MenuButton() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

    void setAccent (juce::Colour c);
    void setText (const juce::String& text, bool quiet);
    void paint (juce::Graphics& g) override { paintMenuButton (g, *this, text, quiet, accent); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    std::function<void (juce::PopupMenu&)> fill;
    std::function<void (int)> chosen;

private:
    juce::String text;
    bool quiet = false;
    juce::Colour accent { 0xffe3a869 };
};

class SwitchButton final : public juce::Component
{
public:
    SwitchButton (Processor&, const juce::String& id, const juce::String& label);

    void setAccent (juce::Colour c) { accent = c; }
    void refresh();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    juce::RangedAudioParameter& parameter;
    juce::String label;
    bool on = false;
    juce::Colour accent { 0xffe3a869 };
};

class SourceChip final : public juce::Component
{
public:
    SourceChip (Processor&, ekaterina::Source);

    void follow (juce::Colour c);
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

private:
    Processor& owner;
    ekaterina::Source source;
    int lfo() const { return source == ekaterina::Source::lfo2 ? 1 : 0; }
    bool used = false;
    int shape = 0;
    ekaterina::Drawing drawn;
    float place = 0.0f;
    float level = 0.0f;
    juce::Colour accent { 0xffe3a869 };
};

class Strip final : public juce::Component
{
public:
    Strip (const juce::String& label, bool springsBack, std::function<void (float)> action);

    void setAccent (juce::Colour c);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override { move (e); }
    void mouseDrag (const juce::MouseEvent& e) override { move (e); }
    void mouseUp (const juce::MouseEvent&) override;

private:
    void move (const juce::MouseEvent&);

    juce::String label;
    bool springs;
    std::function<void (float)> action;
    float value = 0.0f;
    juce::Colour accent { 0xffe3a869 };
};
