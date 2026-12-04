#include "IrisLibTest.h"
#include <gtest/gtest.h>
#include <fstream>
#include <string>
#include <filesystem>

namespace iris::Tests
{
    class LogTest : public IrisLibTest
    {
    };

    TEST_F(LogTest, DataLoggerDoesNotRotateOnReconfiguration)
    {
        const auto testDir =
            std::filesystem::temp_directory_path() / "IRIS_LogTest";

        std::filesystem::remove_all(testDir);
        std::filesystem::create_directories(testDir);

        const auto csvPath = testDir / "framedata.csv";
        const std::string csvFile = csvPath.string();

        for (int i = 0; i < 8; ++i)
        {
            Log::SetDataLoggerFile(csvFile.c_str());
            Log::GetDataLogger()->info("VideoEntry,{}", i);
            Log::GetDataLogger()->flush();
        }

        EXPECT_FALSE(std::filesystem::exists(csvFile + ".1"));
        EXPECT_FALSE(std::filesystem::exists(csvFile + ".2"));

        std::ifstream file(csvPath);
        ASSERT_TRUE(file.is_open());

        std::string line;

        for (int i = 0; i < 8; ++i)
        {
            ASSERT_TRUE(std::getline(file, line));
            EXPECT_EQ("VideoEntry," + std::to_string(i), line);
        }

        EXPECT_FALSE(std::getline(file, line));

        file.close();
        Log::GetDataLogger()->sinks().clear();
        std::filesystem::remove_all(testDir);
    }
}