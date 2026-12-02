// Copyright (C) 2026 Electronic Arts, Inc.  All rights reserved.

// Dedicated pass/fail tests for pattern-detection correctness using real video
// files. Unlike VideoAnalysisTests (which compare frame-by-frame against a
// pre-generated CSV baseline), these tests assert the *expected* outcome:
//   - pattern.mp4   must trigger at least one PatternResult::Fail frame.
//   - nopattern*.mp4 must produce zero PatternResult::Fail frames.
//
// The tests will initially fail if the algorithm has false positives or missed
// detections — that is intentional: they document the known-bad cases and will
// turn green once the algorithm is corrected.
//
// Diagnostic metrics dump
// -----------------------
// To produce a per-frame CSV with pattern metrics for analysis:
//
//   set IRIS_PATTERN_METRICS=C:\path\to\output.csv
//   ctest --preset test-windows -R PatternVideoDetectionTests
//
// The CSV columns are:
//   frame, area, areaThreshold, nComponents, minStripes,
//   lumDiff, lumDiffThreshold, harmful, patternFrameResult

#include "IrisLibTest.h"
#include "iris/VideoAnalyser.h"
#include "iris/FrameData.h"
#include "iris/TotalFlashIncidents.h"
#include <opencv2/videoio.hpp>
#include <cstdlib>
#include <string>

namespace iris::Tests
{

class PatternVideoDetectionTests : public IrisLibTest
{
protected:
    void SetUp() override
    {
        IrisLibTest::SetUp();
    }

    void TearDown() override
    {
        if (videoAnalyser) delete videoAnalyser;
        video.release();
    }

    VideoAnalyser* videoAnalyser = nullptr;
    cv::VideoCapture video;

    void SetVideoAnalyser(const char* sourceVideo)
    {
        if (videoAnalyser != nullptr) delete videoAnalyser;
        videoAnalyser = new VideoAnalyser(&configuration);
        video = cv::VideoCapture(sourceVideo);
        ASSERT_TRUE(videoAnalyser->VideoIsOpen(sourceVideo, video))
            << "Video could not be opened: " << sourceVideo;
    }

    // Runs the full video through pattern analysis and returns true if any
    // frame produced PatternResult::Fail. Mirrors the frame-loop in
    // VideoAnalysisTests::TestVideoAnalysis.
    bool RunAndCheckForPatternFail(const char* sourceVideo)
    {
        SetVideoAnalyser(sourceVideo);

        // Init uses m_videoInfo already populated by VideoIsOpen; the path
        // string is used only for result-file naming, so a placeholder is fine.
        videoAnalyser->Init("./testVideo.mp4");

        // Write a per-video metrics CSV when IRIS_PATTERN_METRICS points to a
        // directory. This lets a single test run capture ALL videos instead of
        // each overwriting a shared file. If the env var is unset, no dump.
        const char* metricsDir = std::getenv("IRIS_PATTERN_METRICS");
        if (metricsDir && metricsDir[0] != '\0')
        {
            std::string base = sourceVideo;
            size_t slash = base.find_last_of("/\\");
            if (slash != std::string::npos) base = base.substr(slash + 1);
            size_t dot = base.find_last_of('.');
            if (dot != std::string::npos) base = base.substr(0, dot);

            std::string dir = metricsDir;
            char last = dir.empty() ? '\0' : dir.back();
            if (last != '/' && last != '\\') dir += '/';
            videoAnalyser->EnablePatternMetricsDump(dir + "metrics_" + base + ".csv");
        }

        cv::Mat frame;
        video.read(frame);
        unsigned int numFrames = 0;
        bool anyFail = false;

        while (!frame.empty())
        {
            FrameData data(numFrames + 1,
                           1000.0 * (double)numFrames / video.get(cv::CAP_PROP_FPS));
            videoAnalyser->AnalyseFrame(frame, numFrames, data);

            if (data.patternFrameResult == PatternResult::Fail)
            {
                anyFail = true;
            }

            video.read(frame);
            numFrames++;
        }

        videoAnalyser->DeInit();
        return anyFail;
    }
};

// --------------------------------------------------------------------------
// pattern.mp4: contains a visually harmful repeating stripe/pattern —
// the detector MUST flag at least one frame as a failure.
TEST_F(PatternVideoDetectionTests, Pattern_Video_Should_Fail)
{
    SKIP_IF_TEST_DATA_MISSING("data/TestVideos/pattern.mp4");
    EXPECT_TRUE(RunAndCheckForPatternFail("data/TestVideos/pattern.mp4"))
        << "pattern.mp4 was expected to produce at least one PatternResult::Fail "
           "frame but the detector did not trigger. "
           "Run with IRIS_PATTERN_METRICS set to inspect per-frame metrics.";
}

// --------------------------------------------------------------------------
// nopattern.mp4: no harmful pattern — the detector must NOT flag it.
TEST_F(PatternVideoDetectionTests, NoPattern_Video_Should_Pass)
{
    SKIP_IF_TEST_DATA_MISSING("data/TestVideos/nopattern.mp4");
    EXPECT_FALSE(RunAndCheckForPatternFail("data/TestVideos/nopattern.mp4"))
        << "nopattern.mp4 produced unexpected PatternResult::Fail frame(s) "
           "(false positive). "
           "Run with IRIS_PATTERN_METRICS set to inspect per-frame metrics.";
}

// --------------------------------------------------------------------------
// nopattern2.mp4: no harmful pattern — the detector must NOT flag it.
TEST_F(PatternVideoDetectionTests, NoPattern2_Video_Should_Pass)
{
    SKIP_IF_TEST_DATA_MISSING("data/TestVideos/nopattern2.mp4");
    EXPECT_FALSE(RunAndCheckForPatternFail("data/TestVideos/nopattern2.mp4"))
        << "nopattern2.mp4 produced unexpected PatternResult::Fail frame(s) "
           "(false positive). "
           "Run with IRIS_PATTERN_METRICS set to inspect per-frame metrics.";
}

// --------------------------------------------------------------------------
// nopattern3.mp4: no harmful pattern — the detector must NOT flag it.
TEST_F(PatternVideoDetectionTests, NoPattern3_Video_Should_Pass)
{
    SKIP_IF_TEST_DATA_MISSING("data/TestVideos/nopattern3.mp4");
    EXPECT_FALSE(RunAndCheckForPatternFail("data/TestVideos/nopattern3.mp4"))
        << "nopattern3.mp4 produced unexpected PatternResult::Fail frame(s) "
           "(false positive). "
           "Run with IRIS_PATTERN_METRICS set to inspect per-frame metrics.";
}

} // namespace iris::Tests
