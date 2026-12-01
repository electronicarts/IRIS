//Copyright (C) 2023-2026 Electronic Arts, Inc.  All rights reserved.

#include "IrisLibTest.h"
#include "iris/VideoAnalyser.h"
#include <opencv2/videoio.hpp>
#include <fstream>
#include <string>
#include "iris/FrameData.h"

namespace iris::Tests
{
	class VideoAnalysisTests : public IrisLibTest {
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
            ASSERT_TRUE(videoAnalyser->VideoIsOpen(sourceVideo, video)) << "Video could not be opened";
		}

		void TestVideoAnalysis(const char* sourceLog, bool timeAnalysis = false)
		{
			std::ifstream logFile;
			logFile.open(sourceLog);

			std::string line;
			std::getline(logFile, line); //discard first line
			std::string testVideo = "./testVideo.mp4";
			
			if (timeAnalysis)
			{
				cv::Size size = videoAnalyser->GetVideoInfo().frameSize;
				videoAnalyser->RealTimeInit(size);
			}
			else
			{
				videoAnalyser->Init(testVideo);
			}
			cv::Mat frame;
			video.read(frame);
			unsigned int numFrames = 0;

			while (!frame.empty())
			{
				FrameData data(numFrames + 1, 1000.0 * (double)numFrames / video.get(cv::CAP_PROP_FPS));
				videoAnalyser->AnalyseFrame(frame, numFrames, data);

				video.read(frame); //obtain new frame
				numFrames++;

				//check framedata
				std::getline(logFile, line);
				CheckFrameData(line, data);
			}

			if (!timeAnalysis)
			{
				EXPECT_EQ(numFrames, videoAnalyser->GetVideoInfo().frameCount) << "Number of frames analysed does not match the video frame count";
			}

			logFile.close();
			videoAnalyser->DeInit();
		}
	
		void CheckFrameData(std::string& line, FrameData& data)
		{
			std::vector<std::string> logFrameData;
			std::stringstream ss(line);
			while (ss.good())
			{
				std::string substr;
				getline(ss, substr, ',');
				logFrameData.push_back(substr);
			}

			EXPECT_EQ(std::stoi(logFrameData[0]), data.Frame) << "Frame: " << data.Frame << '\n';

			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[2]), data.LuminanceAverage)) << "Frame: " << data.Frame << '\n';
			std::string str = data.proportionToPercentage(std::stof(logFrameData[3]));
			EXPECT_EQ(str, data.LuminanceFlashArea) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[4]), data.AverageLuminanceDiff)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[5]), data.AverageLuminanceDiffAcc)) << "Frame: " << data.Frame << '\n';
			
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[6]), data.RedAverage)) << "Frame: " << data.Frame << '\n';
			str = data.proportionToPercentage(std::stof(logFrameData[7]));
			EXPECT_EQ(str, data.RedFlashArea) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[8]), data.AverageRedDiff)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[9]), data.AverageRedDiffAcc)) << "Frame: " << data.Frame << '\n';

			EXPECT_EQ(std::stof(logFrameData[10]), data.PatternRisk) << "Frame: " << data.Frame << '\n';

			EXPECT_EQ(std::stoi(logFrameData[11]), data.LuminanceTransitions) << "Frame: " << data.Frame << '\n';
			EXPECT_EQ(std::stoi(logFrameData[12]), data.RedTransitions) << "Frame: " << data.Frame << '\n';
			EXPECT_EQ(std::stoi(logFrameData[13]), data.LuminanceExtendedFailCount) << "Frame: " << data.Frame << '\n';
			EXPECT_EQ(std::stoi(logFrameData[14]), data.RedExtendedFailCount) << "Frame: " << data.Frame << '\n';

			EXPECT_EQ(std::stoi(logFrameData[15]), (int)data.luminanceFrameResult) << "Frame: " << data.Frame << '\n';
			EXPECT_EQ(std::stoi(logFrameData[16]), (int)data.redFrameResult) << "Frame: " << data.Frame << '\n';
			EXPECT_EQ(std::stoi(logFrameData[17]), (int)data.patternFrameResult) << "Frame: " << data.Frame << '\n';
		}

	};



	TEST_F(VideoAnalysisTests, 2Hz_5s_Video_Test) 
	{
		const char* sourceVideo = "data/TestVideos/2Hz_5s.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/2Hz_5s_RELATIVE.csv");
	}

	TEST_F(VideoAnalysisTests, 2Hz_6s_Video_Test) 
	{
		const char* sourceVideo = "data/TestVideos/2Hz_6s.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/2Hz_6s_RELATIVE.csv");
	}

	TEST_F(VideoAnalysisTests, 3Hz_6s_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/3Hz_6s.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/3Hz_6s_RELATIVE.csv");
	}

	TEST_F(VideoAnalysisTests, extendedFLONG_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/extendedFLONG.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/extendedFLONG_RELATIVE.csv");
	}

	TEST_F(VideoAnalysisTests, GradualRedIncrease_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/GradualRedIncrease.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/GradualRedIncrease_RELATIVE.csv");
	}

	TEST_F(VideoAnalysisTests, gray_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/gray.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/gray_RELATIVE.csv");
	}

	TEST_F(VideoAnalysisTests, intermitentEF_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/intermitentEF.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/intermitentEF_RELATIVE.csv");
	}

	TEST_F(VideoAnalysisTests, RealTime_2Hz_5s_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/2Hz_5s.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/2Hz_5s_RELATIVE.csv", true);
	}

	TEST_F(VideoAnalysisTests, RealTime_2Hz_6s_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/2Hz_6s.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/2Hz_6s_RELATIVE.csv", true);
	}

	TEST_F(VideoAnalysisTests, RealTime_3Hz_6s_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/3Hz_6s.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/3Hz_6s_RELATIVE.csv", true);
	}

	TEST_F(VideoAnalysisTests, RealTime_extendedFLONG_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/extendedFLONG.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/extendedFLONG_RELATIVE.csv", true);
	}

	TEST_F(VideoAnalysisTests, RealTime_GradualRedIncrease_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/GradualRedIncrease.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/GradualRedIncrease_RELATIVE.csv", true);
	}

	TEST_F(VideoAnalysisTests, RealTime_gray_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/gray.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/gray_RELATIVE.csv", true);
	}

	TEST_F(VideoAnalysisTests, RealTime_intermitentEF_Video_Test)
	{
		const char* sourceVideo = "data/TestVideos/intermitentEF.mp4";
		SetVideoAnalyser(sourceVideo);
		TestVideoAnalysis("data/ExpectedVideoLogFiles/intermitentEF_RELATIVE.csv", true);
	}

	//INFO: intermitentEF.mp4 has 199 frames

	TEST_F(VideoAnalysisTests, Set_FrameStart)
	{
		const char* sourceVideo = "data/TestVideos/intermitentEF.mp4";
		if (videoAnalyser != nullptr) delete videoAnalyser;
		videoAnalyser = new VideoAnalyser(&configuration);
		video = cv::VideoCapture(sourceVideo);
		videoAnalyser->SetStartFrame(10);
		ASSERT_TRUE(videoAnalyser->VideoIsOpen(sourceVideo, video)) << "Video could not be opened";
		EXPECT_EQ(videoAnalyser->GetVideoInfo().startFrame, 10);
		EXPECT_EQ(videoAnalyser->GetVideoInfo().endFrame, 200);
		EXPECT_EQ(videoAnalyser->GetVideoInfo().frameCount, 190);
	}

	TEST_F(VideoAnalysisTests, Set_FrameEnd)
	{
		const char* sourceVideo = "data/TestVideos/intermitentEF.mp4";
		if (videoAnalyser != nullptr) delete videoAnalyser;
		videoAnalyser = new VideoAnalyser(&configuration);
		video = cv::VideoCapture(sourceVideo);
		videoAnalyser->SetEndFrame(150);
		ASSERT_TRUE(videoAnalyser->VideoIsOpen(sourceVideo, video)) << "Video could not be opened";
		EXPECT_EQ(videoAnalyser->GetVideoInfo().startFrame, 0);
		EXPECT_EQ(videoAnalyser->GetVideoInfo().endFrame, 150);
		EXPECT_EQ(videoAnalyser->GetVideoInfo().frameCount, 150);
	}

	TEST_F(VideoAnalysisTests, Set_FrameRange)
	{
		const char* sourceVideo = "data/TestVideos/intermitentEF.mp4";
		if (videoAnalyser != nullptr) delete videoAnalyser;
		videoAnalyser = new VideoAnalyser(&configuration);
		video = cv::VideoCapture(sourceVideo);
		videoAnalyser->SetStartFrame(12);
		videoAnalyser->SetEndFrame(142);
		ASSERT_TRUE(videoAnalyser->VideoIsOpen(sourceVideo, video)) << "Video could not be opened";
		EXPECT_EQ(videoAnalyser->GetVideoInfo().startFrame, 12);
		EXPECT_EQ(videoAnalyser->GetVideoInfo().endFrame, 142);
		EXPECT_EQ(videoAnalyser->GetVideoInfo().frameCount, 130);
	}

	TEST_F(VideoAnalysisTests, NoSet_FrameRange)
	{
		const char* sourceVideo = "data/TestVideos/intermitentEF.mp4";
		SetVideoAnalyser(sourceVideo);
		EXPECT_EQ(videoAnalyser->GetVideoInfo().startFrame, 0);
		EXPECT_EQ(videoAnalyser->GetVideoInfo().endFrame, 200);
		EXPECT_EQ(videoAnalyser->GetVideoInfo().frameCount, 200);
	}

	TEST_F(VideoAnalysisTests, Tekken_Pattern_Should_Fail)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestVideos/Tekken_EAvideoversion.mp4");
		const char* sourceVideo = "data/TestVideos/Tekken_EAvideoversion.mp4";
		SetVideoAnalyser(sourceVideo);

		std::string testVideo = "./testVideo.mp4";
		videoAnalyser->Init(testVideo);

		cv::Mat frame;
		video.read(frame);
		unsigned int numFrames = 0;
		bool patternFailDetected = false;
		const unsigned int maxFrames = 600; // Cap to prevent test from hanging

		while (!frame.empty() && numFrames < maxFrames)
		{
			FrameData data(numFrames + 1, 1000.0 * (double)numFrames / video.get(cv::CAP_PROP_FPS));
			videoAnalyser->AnalyseFrame(frame, numFrames, data);

			if (data.patternFrameResult == PatternResult::Fail)
			{
				patternFailDetected = true;
				break; // No need to process remaining frames once a fail is found
			}

			video.read(frame);
			numFrames++;
		}

		videoAnalyser->DeInit();

		EXPECT_TRUE(patternFailDetected) << "Pattern detection should have reported Fail for at least one frame in the Tekken video";
	}

	// Building.mp4 is a videogame video of a building exterior. It contains
	// repetitive architectural elements (windows, brickwork) that could
	// superficially resemble a pattern, but it should NOT trigger a pattern
	// failure because it does not meet the W3C harmful-pattern criteria.
	TEST_F(VideoAnalysisTests, Building_Should_Not_Fail_Pattern)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestVideos/Building.mp4");
		const char* sourceVideo = "data/TestVideos/Building.mp4";
		SetVideoAnalyser(sourceVideo);

		std::string testVideo = "./testVideo.mp4";
		videoAnalyser->Init(testVideo);

		cv::Mat frame;
		video.read(frame);
		unsigned int numFrames = 0;
		bool patternFailDetected = false;

		while (!frame.empty())
		{
			FrameData data(numFrames + 1, 1000.0 * (double)numFrames / video.get(cv::CAP_PROP_FPS));
			videoAnalyser->AnalyseFrame(frame, numFrames, data);

			if (data.patternFrameResult == PatternResult::Fail)
			{
				patternFailDetected = true;
				break;
			}

			video.read(frame);
			numFrames++;
		}

		videoAnalyser->DeInit();

		EXPECT_FALSE(patternFailDetected) << "Pattern detection should NOT have reported Fail for any frame in the Building video";
	}

	// Stairs.mp4 is a videogame video of a staircase. The repeating step
	// structure has a regular spatial frequency, but it should NOT trigger a
	// pattern failure because it does not meet the W3C harmful-pattern criteria.
	TEST_F(VideoAnalysisTests, Stairs_Should_Not_Fail_Pattern)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestVideos/Stairs.mp4");
		const char* sourceVideo = "data/TestVideos/Stairs.mp4";
		SetVideoAnalyser(sourceVideo);

		std::string testVideo = "./testVideo.mp4";
		videoAnalyser->Init(testVideo);

		cv::Mat frame;
		video.read(frame);
		unsigned int numFrames = 0;
		bool patternFailDetected = false;

		while (!frame.empty())
		{
			FrameData data(numFrames + 1, 1000.0 * (double)numFrames / video.get(cv::CAP_PROP_FPS));
			videoAnalyser->AnalyseFrame(frame, numFrames, data);

			if (data.patternFrameResult == PatternResult::Fail)
			{
				patternFailDetected = true;
				break;
			}

			video.read(frame);
			numFrames++;
		}

		videoAnalyser->DeInit();

		EXPECT_FALSE(patternFailDetected) << "Pattern detection should NOT have reported Fail for any frame in the Stairs video";
	}
}