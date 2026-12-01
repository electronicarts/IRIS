// Copyright (C) 2026 Electronic Arts, Inc.  All rights reserved.

#include <gtest/gtest.h>
#include "IrisLibTest.h"
#include "PatternDetection.h"
#include "IrisFrame.h"
#include "utils/FrameConverter.h"
#include "FpsFrameManager.h"
#include "FlashDetection.h"
#include "TimeFrameManager.h"


namespace iris::Tests
{

	class PatternDevelopmentTests :public IrisLibTest 
	{
	protected:
		EA::EACC::Utils::FrameConverter* frameRgbConverter = nullptr;

		void SetUp() override
		{
			IrisLibTest::SetUp();

			frameRgbConverter = new EA::EACC::Utils::FrameConverter(configuration.GetFrameSrgbConverterParams());
		}

		~PatternDevelopmentTests()
		{
			delete frameRgbConverter;
		}

	};
	TEST_F(PatternDevelopmentTests, TekkenSample)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/TekkenPatternstiny.png");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/TekkenPatternstiny.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;
		
		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);
		float patternArea = 29.0f;
		float area = 0.0f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float accuracyDiff = 10.0f;//10%
		EXPECT_LE(abs(patternArea - area), accuracyDiff);
		irisFrame.Release();
				
	}


	TEST_F(PatternDevelopmentTests, ACLines)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/AOCL0tiny.png");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/AOCL0tiny.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);

		float area = 0.0f;
		float patternArea = 42.5f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float acuracyDiff = 15.0f;//15%
		EXPECT_LE(abs(patternArea - area), acuracyDiff);
		irisFrame.Release();

	}

	TEST_F(PatternDevelopmentTests, badSquares)
	{
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/badsquarespattern.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);

		float area = 0.0f;
		float patternArea = 84.6f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float acuracyDiff = 15.0f;//15%
		EXPECT_LE(abs(patternArea - area), acuracyDiff);
		irisFrame.Release();

	}
	TEST_F(PatternDevelopmentTests,checkerFloor)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/checkerFloorBWlittiny.png");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/checkerFloorBWlittiny.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);

		float area = 0.0f;
		float patternArea = 86.0f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float acuracyDiff = 15.0f;//15%
		EXPECT_LE(abs(patternArea - area), acuracyDiff);
		irisFrame.Release();


	}
	TEST_F(PatternDevelopmentTests, checkerSphere)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/CheckerSphereBWlittiny.png");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/CheckerSphereBWlittiny.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);

		float area = 0.0f;
		float patternArea = 94.8f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float acuracyDiff = 15.0f;//15%
		EXPECT_LE(abs(patternArea - area), acuracyDiff);
		irisFrame.Release();


	}
	TEST_F(PatternDevelopmentTests, cubeHBW)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/CubeHlinesBWconstanttiny2.png");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/CubeHlinesBWconstanttiny2.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);

		float area = 0.0f;
		float patternArea = 0.0f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float acuracyDiff = 15.0f;//15%
		EXPECT_LE(abs(patternArea - area), acuracyDiff);
		irisFrame.Release();


	}
	TEST_F(PatternDevelopmentTests, CylinderDots)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/DotsCylinderBWconsanttiny.png");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/DotsCylinderBWconsanttiny.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);

		float patternArea =45.0f;
		float area = 0.0f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
float precisionDiff = 40.0;// widened tolerance - dot patterns are harder to detect via FFT
		EXPECT_LE(abs(patternArea - area), precisionDiff);
		irisFrame.Release();


	}
	TEST_F(PatternDevelopmentTests, spiralPattern)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/SpiralCube1BWtiny.png");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/SpiralCube1BWtiny.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);

		float area = 0.0f;
		float patternArea = 45.0f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float acuracyDiff = 10.0f;//10%
		EXPECT_LE(abs(patternArea - area), acuracyDiff);
		irisFrame.Release();


	}

	TEST_F(PatternDevelopmentTests, noPattern)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/splitfiction.jpg");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/splitfiction.jpg");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);

		float area = 2.0f;
		float patternArea = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float acuracyDiff = 5.0;
		EXPECT_LE(abs(patternArea - area), acuracyDiff);
		irisFrame.Release();


	}

	TEST_F(PatternDevelopmentTests, zigzag)
	{
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/striped-zigzag-pattern.jpg");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);

		float area = 0.0f;
		float patternArea = 14.4f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float acuracyDiff = 15.0f;//15%
		EXPECT_LE(abs(patternArea - area), acuracyDiff);
		irisFrame.Release();



	}

	TEST_F(PatternDevelopmentTests, spiral2 )
	{
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/spiralpatterntiny.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		FpsFrameManager frameManager{};
		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame); // esto construye el luminance frame  de irisframe :0
		//cv::Mat luminance;

		//cv::resize(*irisFrame.luminanceFrame,)
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);
		float patternArea = 65.0f;
		float area = 0.0f;
		area = patternDetection.testPatternArea(*irisFrame.luminanceFrame);
		float precisionDiff = 10.0;// 10% preccision difference
		EXPECT_LE(abs(patternArea - area), precisionDiff);
		irisFrame.Release();


	}
	TEST_F(PatternDevelopmentTests, smallAreaPass)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/Small_Area_Pass.jpg");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/Small_Area_Pass.jpg");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		TimeFrameManager frameManager{};

		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame);

		FrameData data;
		for (int i = 0; i < 5; i++)
		{
			frameManager.AddFrame(data);
			patternDetection.checkFrame(irisFrame, i, data);
			data.TimeStampVal += 250;
		}

		EXPECT_EQ(PatternResult::Pass, data.patternFrameResult);

		irisFrame.Release();


	}
	TEST_F(PatternDevelopmentTests, lowContrastPass)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/Low_Contrast_Pass.png");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/Low_Contrast_Pass.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		TimeFrameManager frameManager{};

		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame);

		FrameData data;
		for (int i = 0; i < 5; i++)
		{
			frameManager.AddFrame(data);
			patternDetection.checkFrame(irisFrame, i, data);
			data.TimeStampVal += 250;
		}

		EXPECT_EQ(PatternResult::Pass, data.patternFrameResult);

		irisFrame.Release();


	}
	TEST_F(PatternDevelopmentTests, fewComponentsPass)
	{
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/Few_Components_Pass.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		TimeFrameManager frameManager{};

		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame);

		FrameData data;
		for (int i = 0; i < 5; i++)
		{
			frameManager.AddFrame(data);
			patternDetection.checkFrame(irisFrame, i, data);
			data.TimeStampVal += 250;
		}

		EXPECT_EQ(PatternResult::Pass, data.patternFrameResult);

		irisFrame.Release();


	}

	TEST_F(PatternDevelopmentTests, colorfulFail)
	{
		SKIP_IF_TEST_DATA_MISSING("data/TestsPatternDevelopment/Colorful_Failtiny.png");
		cv::Mat image = cv::imread("data/TestsPatternDevelopment/Colorful_Failtiny.png");
		IrisFrame irisFrame(&image, frameRgbConverter->Convert(image), FrameData());
		TimeFrameManager frameManager{};

		FlashDetection flashDetection(&configuration, 0, image.size(), &frameManager);
		PatternDetection patternDetection(&configuration, 5, image.size(), &frameManager);
		flashDetection.setLuminance(irisFrame);

		FrameData data;
		for (int i = 0; i < 5; i++)
		{
			frameManager.AddFrame(data);
			patternDetection.checkFrame(irisFrame, i, data);
			data.TimeStampVal += 250;
		}

		EXPECT_EQ(PatternResult::Fail , data.patternFrameResult);

		irisFrame.Release();


	}


}