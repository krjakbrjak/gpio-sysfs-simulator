#include "driver.h"
#include <algorithm>
#include <gtest/gtest.h>

using namespace gpio;

TEST(DirectionTest, FromString) {
    EXPECT_EQ(from_string("in"), Direction::Input);
    EXPECT_EQ(from_string("out"), Direction::Output);
    EXPECT_EQ(from_string(" out\n"), Direction::Output);
    auto result = from_string("sideways");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::InvalidDirection);
}

TEST(DirectionTest, ToString) {
    EXPECT_EQ(to_string(Direction::Input), "in");
    EXPECT_EQ(to_string(Direction::Output), "out");
}

TEST(PinTest, DirectionSetGet) {
    Pin pin;
    pin.set_direction(Direction::Input);
    EXPECT_EQ(pin.get_direction(), Direction::Input);
    pin.set_direction(Direction::Output);
    EXPECT_EQ(pin.get_direction(), Direction::Output);
}

TEST(PinTest, ValueSetGet) {
    Pin pin;
    pin.set_direction(Direction::Output);
    EXPECT_TRUE(pin.set_value(true).has_value());
    EXPECT_TRUE(pin.get_value());
    EXPECT_TRUE(pin.set_value(false).has_value());
    EXPECT_FALSE(pin.get_value());
}

TEST(PinTest, ValueSetFailsIfInput) {
    Pin pin;
    pin.set_direction(Direction::Input);
    auto result = pin.set_value(true);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::PinIsInput);
}

TEST(DriverTest, ExportUnexportPin) {
    Driver drv;
    EXPECT_TRUE(drv.export_pin(5).has_value());
    EXPECT_TRUE(drv.is_exported(5));
    auto pins = drv.get_pins();
    EXPECT_NE(std::find(pins.begin(), pins.end(), static_cast<uint32_t>(5)), pins.end());
    EXPECT_TRUE(drv.unexport_pin(5).has_value());
    EXPECT_FALSE(drv.is_exported(5));
    pins = drv.get_pins();
    EXPECT_EQ(std::find(pins.begin(), pins.end(), static_cast<uint32_t>(5)), pins.end());
}

TEST(DriverTest, ExportFailsIfAlreadyExported) {
    Driver drv;
    EXPECT_TRUE(drv.export_pin(5).has_value());
    auto result = drv.export_pin(5);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::AlreadyExported);
}

TEST(DriverTest, UnexportFailsIfNotExported) {
    Driver drv;
    auto result = drv.unexport_pin(5);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::NotExported);
}

TEST(DriverTest, SetGetDirectionValue) {
    Driver drv;
    EXPECT_TRUE(drv.export_pin(7).has_value());
    EXPECT_TRUE(drv.set_direction(7, Direction::Input).has_value());
    EXPECT_EQ(drv.get_direction(7), Direction::Input);
    EXPECT_TRUE(drv.set_direction(7, Direction::Output).has_value());
    EXPECT_EQ(drv.get_direction(7), Direction::Output);
    EXPECT_TRUE(drv.set_value(7, true).has_value());
    EXPECT_EQ(drv.get_value(7), true);
    EXPECT_TRUE(drv.set_value(7, false).has_value());
    EXPECT_EQ(drv.get_value(7), false);
}

TEST(DriverTest, SetValueFailsIfInput) {
    Driver drv;
    EXPECT_TRUE(drv.export_pin(8).has_value());
    EXPECT_TRUE(drv.set_direction(8, Direction::Input).has_value());
    auto result = drv.set_value(8, true);
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), Error::PinIsInput);
}

TEST(DriverTest, AccessToUnexportedPinFails) {
    Driver drv;
    EXPECT_EQ(drv.get_value(12345).error_or(Error::PinIsInput), Error::NotExported);
    EXPECT_EQ(drv.get_direction(12345).error_or(Error::PinIsInput), Error::NotExported);
    EXPECT_EQ(drv.set_value(12345, true).error_or(Error::PinIsInput), Error::NotExported);
    EXPECT_EQ(drv.set_direction(12345, Direction::Input).error_or(Error::PinIsInput), Error::NotExported);
}
