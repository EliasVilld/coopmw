#include <components/openmw-mp/TimedLog.hpp>

#include <gtest/gtest.h>

int main(int argc, char** argv)
{
    LOG_INIT(TimedLog::LOG_FATAL);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
