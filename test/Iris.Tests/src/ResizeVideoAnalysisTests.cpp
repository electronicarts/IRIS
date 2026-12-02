// Copyright (C) 2026 Electronic Arts, Inc.  All rights reserved.

#include "IrisLibTest.h"
#include "iris/VideoAnalyser.h"
#include <opencv2/videoio.hpp>
#include <fstream>
#include <string>
#include "iris/FrameData.h"

namespace iris::Tests
{
	class ResizeVideoAnalysisTest : public IrisLibTest 
	{
	protected:
		void SetUp() override {
			IrisLibTest::SetUp();
		}

		void TestResizeVideoAnalysis(VideoAnalyser& videoAnalyser, cv::VideoCapture& video, const char* sourceLog)
		{
			std::ifstream logFile;
			logFile.open(sourceLog);

			std::string line;
			std::getline(logFile, line); //discard first line
			std::string testVideo = "./testVideo.mp4";
			
			configuration.SetFrameResizeEnabled(true);
			videoAnalyser.Init(testVideo);
			
			cv::Mat frame;
			video.read(frame);
			unsigned int numFrames = 0;

			while (!frame.empty())
			{
				FrameData data(numFrames + 1, 1000.0 * (double)numFrames / videoAnalyser.GetVideoInfo().fps);

				cv::resize(frame, frame, videoAnalyser.GetVideoInfo().frameSize);
				videoAnalyser.AnalyseFrame(frame, numFrames, data);

				video.read(frame); //obtain new frame
				numFrames++;

				//check framedata
				std::getline(logFile, line);
				CheckFrameData(line, data);
			}

			logFile.close();
			videoAnalyser.DeInit();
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

			float errorMargin = 0.4f;
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[2]), data.LuminanceAverage, errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[3]), std::stof(data.LuminanceFlashArea), errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[4]), data.AverageLuminanceDiff, errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[5]), data.AverageLuminanceDiffAcc, errorMargin)) << "Frame: " << data.Frame << '\n';

			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[6]), data.RedAverage, errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[7]), std::stof(data.RedFlashArea), errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[8]), data.AverageRedDiff, errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stof(logFrameData[9]), data.AverageRedDiffAcc, errorMargin)) << "Frame: " << data.Frame << '\n';

			errorMargin = 1.0f;
			EXPECT_TRUE(CompareFloat(std::stoi(logFrameData[10]), data.LuminanceTransitions, errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stoi(logFrameData[11]), data.RedTransitions, errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stoi(logFrameData[12]), data.LuminanceExtendedFailCount, errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stoi(logFrameData[13]), data.RedExtendedFailCount, errorMargin)) << "Frame: " << data.Frame << '\n';

			EXPECT_TRUE(CompareFloat(std::stoi(logFrameData[14]), (int)data.luminanceFrameResult, errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stoi(logFrameData[15]), (int)data.redFrameResult, errorMargin)) << "Frame: " << data.Frame << '\n';
			EXPECT_TRUE(CompareFloat(std::stoi(logFrameData[18]), (int)data.patternFrameResult, errorMargin)) << "Frame: " << data.Frame << '\n';
		}
	};

	TEST_F(ResizeVideoAnalysisTest, Beta_Main_Menu_Test)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestResizeVideos/Beta Main Menu_027960f0-662e-4b0b-a21d-321283e0cb92.mp4");
		const char* sourceVideo = "data/TestResizeVideos/Beta Main Menu_027960f0-662e-4b0b-a21d-321283e0cb92.mp4";
		VideoAnalyser videoAnalyser(&configuration);

		cv::VideoCapture video(sourceVideo);
		if (videoAnalyser.VideoIsOpen(sourceVideo, video))
		{
			TestResizeVideoAnalysis(videoAnalyser, video, "data/ExpectedResizedVideoLogFiles/Beta Main Menu_027960f0-662e-4b0b-a21d-321283e0cb92.csv");
		}
	}

	TEST_F(ResizeVideoAnalysisTest, blinging_lights_Test)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestResizeVideos/blinging lights.mp4");
		const char* sourceVideo = "data/TestResizeVideos/blinging lights.mp4";
		VideoAnalyser videoAnalyser(&configuration);

		cv::VideoCapture video(sourceVideo);
		if (videoAnalyser.VideoIsOpen(sourceVideo, video))
		{
			TestResizeVideoAnalysis(videoAnalyser, video, "data/ExpectedResizedVideoLogFiles/blinging lights.csv");
		}
	}

	TEST_F(ResizeVideoAnalysisTest, Dead_Space_Gameplay_1080p_Test)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestResizeVideos/Dead Space - Gameplay 1080p.mp4");
		const char* sourceVideo = "data/TestResizeVideos/Dead Space - Gameplay 1080p.mp4";
		VideoAnalyser videoAnalyser(&configuration);

		cv::VideoCapture video(sourceVideo);
		if (videoAnalyser.VideoIsOpen(sourceVideo, video))
		{
			TestResizeVideoAnalysis(videoAnalyser, video, "data/ExpectedResizedVideoLogFiles/Dead Space - Gameplay 1080p.csv");
		}
	}
	TEST_F(ResizeVideoAnalysisTest, EA03_Mood_Loop_09_cut_Test)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestResizeVideos/EA03_Mood_Loop_09 cut.mp4");
		const char* sourceVideo = "data/TestResizeVideos/EA03_Mood_Loop_09 cut.mp4";
		VideoAnalyser videoAnalyser(&configuration);

		cv::VideoCapture video(sourceVideo);
		if (videoAnalyser.VideoIsOpen(sourceVideo, video))
		{
			TestResizeVideoAnalysis(videoAnalyser, video, "data/ExpectedResizedVideoLogFiles/EA03_Mood_Loop_09 cut.csv");
		}
	}
	TEST_F(ResizeVideoAnalysisTest, Helicopter_Chaff_Flash_Video_Test)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestResizeVideos/Helicopter Chaff Flash Video_ae8179f9-d9b1-47e4-996c-5f72f23a61d9.mp4");
		const char* sourceVideo = "data/TestResizeVideos/Helicopter Chaff Flash Video_ae8179f9-d9b1-47e4-996c-5f72f23a61d9.mp4";
		VideoAnalyser videoAnalyser(&configuration);

		cv::VideoCapture video(sourceVideo);
		if (videoAnalyser.VideoIsOpen(sourceVideo, video))
		{
			TestResizeVideoAnalysis(videoAnalyser, video, "data/ExpectedResizedVideoLogFiles/Helicopter Chaff Flash Video_ae8179f9-d9b1-47e4-996c-5f72f23a61d9.csv");
		}
	}
	TEST_F(ResizeVideoAnalysisTest, LED_Leuchtbalken_gelb_klein_und_extrem_hell_Test)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestResizeVideos/LED Leuchtbalken gelb klein und extrem hell.mp4");
		const char* sourceVideo = "data/TestResizeVideos/LED Leuchtbalken gelb klein und extrem hell.mp4";
		VideoAnalyser videoAnalyser(&configuration);

		cv::VideoCapture video(sourceVideo);
		if (videoAnalyser.VideoIsOpen(sourceVideo, video))
		{
			TestResizeVideoAnalysis(videoAnalyser, video, "data/ExpectedResizedVideoLogFiles/LED Leuchtbalken gelb klein und extrem hell.csv");
		}
	}
	TEST_F(ResizeVideoAnalysisTest, Helicopter_Light_Map_Test)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestResizeVideos/Helicopter Light Map [RENEWAL].mp4");
		const char* sourceVideo = "data/TestResizeVideos/Helicopter Light Map [RENEWAL].mp4";
		VideoAnalyser videoAnalyser(&configuration);

		cv::VideoCapture video(sourceVideo);
		if (videoAnalyser.VideoIsOpen(sourceVideo, video))
		{
			TestResizeVideoAnalysis(videoAnalyser, video, "data/ExpectedResizedVideoLogFiles/Helicopter Light Map [RENEWAL].csv");
		}
	}
	TEST_F(ResizeVideoAnalysisTest, PC_Thermite_Grenade_Video_1_converted_Test)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestResizeVideos/PC Thermite Grenade Video_1_converted.mp4");
		const char* sourceVideo = "data/TestResizeVideos/PC Thermite Grenade Video_1_converted.mp4";
		VideoAnalyser videoAnalyser(&configuration);

		cv::VideoCapture video(sourceVideo);
		if (videoAnalyser.VideoIsOpen(sourceVideo, video))
		{
			TestResizeVideoAnalysis(videoAnalyser, video, "data/ExpectedResizedVideoLogFiles/PC Thermite Grenade Video_1_converted.csv");
		}
	}
	TEST_F(ResizeVideoAnalysisTest, Regression_3_Muzzle_Flash_Test)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestResizeVideos/Regression 3- Muzzle Flash_1476bb8b-20a2-4085-bcbb-a9f7a5b494ff.mp4");
		const char* sourceVideo = "data/TestResizeVideos/Regression 3- Muzzle Flash_1476bb8b-20a2-4085-bcbb-a9f7a5b494ff.mp4";
		VideoAnalyser videoAnalyser(&configuration);

		cv::VideoCapture video(sourceVideo);
		if (videoAnalyser.VideoIsOpen(sourceVideo, video))
		{
			TestResizeVideoAnalysis(videoAnalyser, video, "data/ExpectedResizedVideoLogFiles/Regression 3- Muzzle Flash_1476bb8b-20a2-4085-bcbb-a9f7a5b494ff.csv");
		}
	}
}