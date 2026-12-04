#include <catch2/catch.hpp>

#include <TestHarness/AudioDiagRules.h>

#include <limits>
#include <string>

using namespace TestHarness::AudioWatch;

TEST_CASE("ScanPcmBuffer classifies normal, silent, non-finite, and clipping buffers", "[audio_diag]")
{
    SECTION("empty or zero buffers report AllZero")
    {
        const PcmScan cEmpty = ScanPcmBuffer(nullptr, 0);
        CHECK(cEmpty.AllZero);
        CHECK(cEmpty.Nan == 0);
        CHECK(cEmpty.Inf == 0);
        CHECK(cEmpty.PeakAbs == 0.0f);
        CHECK(cEmpty.Rms == 0.0f);

        const float cZeros[4]{};
        const PcmScan cZero = ScanPcmBuffer(cZeros, 4);
        CHECK(cZero.AllZero);
        CHECK(cZero.Rms == 0.0f);
    }

    SECTION("normal audio computes peak and rms")
    {
        const float cSamples[4]{0.5f, -0.5f, 0.5f, -0.5f};
        const PcmScan cScan = ScanPcmBuffer(cSamples, 4);
        CHECK_FALSE(cScan.AllZero);
        CHECK(cScan.Nan == 0);
        CHECK(cScan.Inf == 0);
        CHECK(cScan.Over10 == 0);
        CHECK(cScan.Over1e6 == 0);
        CHECK(cScan.PeakAbs == Approx(0.5f));
        CHECK(cScan.Rms == Approx(0.5f));
    }

    SECTION("NaN, Inf, >10, and >1e6 samples are counted")
    {
        const float cNan = std::numeric_limits<float>::quiet_NaN();
        const float cInf = std::numeric_limits<float>::infinity();
        const float cSamples[6]{0.25f, cNan, cInf, -cInf, 15.0f, -2.0e6f};
        const PcmScan cScan = ScanPcmBuffer(cSamples, 6);
        CHECK_FALSE(cScan.AllZero);
        CHECK(cScan.Nan == 1);
        CHECK(cScan.Inf == 2);
        CHECK(cScan.Over10 == 2);
        CHECK(cScan.Over1e6 == 1);
        CHECK(cScan.PeakAbs == Approx(2.0e6f));
    }
}

TEST_CASE("AudioEventRing keeps only the newest entries in order", "[audio_diag]")
{
    AudioEventRing<4> ring;
    for (uint32_t i = 0; i < 6; ++i)
        ring.Push({.TimeUs = static_cast<int64_t>(i * 10), .Kind = AudioEventKind::VoiceCreate, .A = i});

    CHECK(ring.TotalPushed() == 6);
    const auto cSnap = ring.Snapshot();
    REQUIRE(cSnap.size() == 4);
    CHECK(cSnap[0].A == 2);
    CHECK(cSnap[1].A == 3);
    CHECK(cSnap[2].A == 4);
    CHECK(cSnap[3].A == 5);

    ring.Clear();
    CHECK(ring.TotalPushed() == 0);
    CHECK(ring.Snapshot().empty());
}

TEST_CASE("AudioWatchdog emits faults immediately and respects cooldowns", "[audio_diag]")
{
    AudioWatchdog dog;
    AudioWatchdogSample s{.NowMs = 1000, .XapoAttached = true, .XapoCallbacks = 10, .MasterVolume = 1.0f};
    REQUIRE(dog.Step(s).empty());

    SECTION("PCM, critical error, OS event, thread stop, and DSP counters")
    {
        s.NowMs = 1500;
        s.XapoCallbacks = 60;
        s.XapoNan = 2;
        s.XapoInf = 1;
        s.XapoOver10 = 3;
        s.CriticalErrors = 1;
        s.OsEventSeq = 1;
        s.EngineBadTotal = 4;
        s.ThreadStop = true;

        const auto cFirst = dog.Step(s);
        REQUIRE(cFirst.size() == 7);
        CHECK(std::string(cFirst[0].Kind) == "master_pcm_nan");
        CHECK(cFirst[0].Detail == 2);
        CHECK(std::string(cFirst[1].Kind) == "master_pcm_inf");
        CHECK(std::string(cFirst[2].Kind) == "master_pcm_spike");
        CHECK(std::string(cFirst[3].Kind) == "xaudio_critical_error");
        CHECK(std::string(cFirst[4].Kind) == "audio_thread_stopped");
        CHECK(std::string(cFirst[5].Kind) == "os_device_event");
        CHECK(std::string(cFirst[6].Kind) == "engine_dsp_bad");

        // Cooldown blocks another NaN fault inside 10s, then permits it after 10s.
        s.NowMs = 5000;
        s.XapoCallbacks = 100;
        s.XapoNan = 3;
        CHECK(dog.Step(s).empty());

        s.NowMs = 11500;
        s.XapoCallbacks = 200;
        s.XapoNan = 4;
        const auto cAfter = dog.Step(s);
        REQUIRE(cAfter.size() == 1);
        CHECK(std::string(cAfter[0].Kind) == "master_pcm_nan");
        CHECK(cAfter[0].Detail == 1);
    }

    SECTION("stalled XAPO triggers after 1000ms and resets on progress")
    {
        s.NowMs = 1500;
        CHECK(dog.Step(s).empty());

        s.NowMs = 2000;
        const auto cStall = dog.Step(s);
        REQUIRE(cStall.size() == 1);
        CHECK(std::string(cStall[0].Kind) == "master_xapo_stalled");
        CHECK(cStall[0].Detail == 1000);

        s.NowMs = 2500;
        s.XapoCallbacks = 11;
        CHECK(dog.Step(s).empty());
    }

    SECTION("silent_while_active is suppressed at zero master volume and fires at audible gain")
    {
        s.NowMs = 1500;
        s.XapoCallbacks = 20;
        s.SilentStreak = 120;
        s.ActiveSourceVoices = 4;
        s.MasterVolume = 0.0f;
        CHECK(dog.Step(s).empty());

        s.NowMs = 2000;
        s.XapoCallbacks = 30;
        s.MasterVolume = 1.0f;
        const auto cSilent = dog.Step(s);
        REQUIRE(cSilent.size() == 1);
        CHECK(std::string(cSilent[0].Kind) == "master_silent_while_active");
        CHECK(cSilent[0].Detail == 120);
    }
}
