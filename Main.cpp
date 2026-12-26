#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include <cmath>

constexpr int kRows = 2, kSteps = 16;

// Menghitung kapan pindah ke langkah berikutnya, akurat per sample.
struct Clock
{
    double remaining = 0.0;
    int step = -1;

    bool tick (double samplesPerStep)
    {
        const bool fire = remaining <= 0.0;
        if (fire) { step = (step + 1) % kSteps; remaining += samplesPerStep; }
        remaining -= 1.0;
        return fire;
    }
};

static void selfCheck()
{
    Clock c;
    int fired = 0;
    for (int i = 0; i < 4 * 17; ++i)
        fired += c.tick (4.0) ? 1 : 0;
    jassert (fired == 17 && c.step == 0);
    juce::ignoreUnused (fired);
}

class MainComponent : public juce::AudioAppComponent, private juce::Timer
{
public:
    MainComponent()
    {
        selfCheck();

        for (int r = 0; r < kRows; ++r)
            for (int s = 0; s < kSteps; ++s)
            {
                auto& b = buttons[r][s];
                b.setClickingTogglesState (true);
                b.setColour (juce::TextButton::buttonOnColourId, juce::Colours::orange);
                b.setTitle (juce::String (r == 0 ? "Kick " : "Hat ") + juce::String (s + 1));
                b.onClick = [this, r, s] { on[r][s] = buttons[r][s].getToggleState(); };
                addAndMakeVisible (b);
            }

        play.onClick = [this]
        {
            playing = ! playing.load();
            play.setButtonText (playing ? "Stop" : "Play");
        };
        addAndMakeVisible (play);

        tempo.setRange (60.0, 200.0, 1.0);
        tempo.setValue (120.0);
        tempo.setTextValueSuffix (" BPM");
        tempo.onValueChange = [this] { bpm = tempo.getValue(); };
        addAndMakeVisible (tempo);

        for (int r = 0; r < kRows; ++r)
        {
            names[r].setText (r == 0 ? "Kick" : "Hat", juce::dontSendNotification);
            addAndMakeVisible (names[r]);
        }

        setSize (760, 180);
        setAudioChannels (0, 2);
        startTimerHz (30);
    }

    ~MainComponent() override { shutdownAudio(); }

    void prepareToPlay (int, double rate) override { sampleRate = rate; }
    void releaseResources() override {}

    // Thread audio: jangan alokasi memori, lock, atau akses file di sini.
    void getNextAudioBlock (const juce::AudioSourceChannelInfo& info) override
    {
        info.clearActiveBufferRegion();
        const bool isPlaying = playing;
        if (! isPlaying) { clock = {}; shownStep = -1; }

        const double samplesPerStep = sampleRate * 60.0 / bpm.load() / 4.0;

        for (int i = 0; i < info.numSamples; ++i)
        {
            if (isPlaying && clock.tick (samplesPerStep))
            {
                if (on[0][clock.step]) { kickTime = 0.0; kickPhase = 0.0; }
                if (on[1][clock.step]) hatTime = 0.0;
                shownStep = clock.step;
            }

            const float out = nextKick() + nextHat();
            for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
                info.buffer->addSample (ch, info.startSample + i, out);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (10);
        auto top = area.removeFromTop (40);
        play.setBounds (top.removeFromLeft (100));
        tempo.setBounds (top);
        area.removeFromTop (10);

        for (int r = 0; r < kRows; ++r)
        {
            auto row = area.removeFromTop (50);
            names[r].setBounds (row.removeFromLeft (60));
            const int w = row.getWidth() / kSteps;
            for (auto& b : buttons[r])
                b.setBounds (row.removeFromLeft (w).reduced (2, 6));
        }
    }

private:
    // Suara disintesis, jadi belum butuh file sample.
    float nextKick()
    {
        if (kickTime > 0.4) return 0.0f;
        const double freq = 50.0 + 100.0 * std::exp (-kickTime * 30.0);
        kickPhase += juce::MathConstants<double>::twoPi * freq / sampleRate;
        const double v = std::sin (kickPhase) * std::exp (-kickTime * 10.0);
        kickTime += 1.0 / sampleRate;
        return (float) (0.7 * v);
    }

    float nextHat()
    {
        if (hatTime > 0.08) return 0.0f;
        const float noise = random.nextFloat() * 2.0f - 1.0f;
        const float v = noise * (float) std::exp (-hatTime * 60.0);
        hatTime += 1.0 / sampleRate;
        return 0.2f * v;
    }

    void timerCallback() override
    {
        const int current = shownStep;
        for (auto& row : buttons)
            for (int s = 0; s < kSteps; ++s)
                row[s].setColour (juce::TextButton::buttonColourId,
                                  s == current ? juce::Colours::white.withAlpha (0.5f)
                                  : (s / 4) % 2 == 0 ? juce::Colours::darkslategrey
                                                     : juce::Colours::darkgrey);
    }

    std::array<std::array<juce::TextButton, kSteps>, kRows> buttons;
    std::array<std::array<std::atomic<bool>, kSteps>, kRows> on {};
    std::array<juce::Label, kRows> names;
    juce::TextButton play { "Play" };
    juce::Slider tempo;

    std::atomic<bool> playing { false };
    std::atomic<double> bpm { 120.0 };
    std::atomic<int> shownStep { -1 };

    Clock clock;
    juce::Random random;
    double sampleRate = 44100.0;
    double kickTime = 1.0, kickPhase = 0.0, hatTime = 1.0;
};

class MainWindow : public juce::DocumentWindow
{
public:
    MainWindow() : DocumentWindow ("BeatKu", juce::Colours::black, allButtons)
    {
        setUsingNativeTitleBar (true);
        setContentOwned (new MainComponent(), true);
        centreWithSize (getWidth(), getHeight());
        setVisible (true);
    }

    void closeButtonPressed() override
    {
        juce::JUCEApplication::getInstance()->systemRequestedQuit();
    }
};

class BeatKuApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "BeatKu"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    void initialise (const juce::String&) override      { window = std::make_unique<MainWindow>(); }
    void shutdown() override                            { window.reset(); }

private:
    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION (BeatKuApp)
