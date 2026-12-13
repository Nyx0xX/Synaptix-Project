#include "TestHarness.h"

#include "render/SceneTarget.h"

#include <limits>

using synaptix::render::SceneTarget;

SYN_TEST(SceneTarget, ScaleIsClampedToHalfAndOne)
{
    SYN_CHECK_EQ(SceneTarget::ClampScale(0.1), 0.5);
    SYN_CHECK_EQ(SceneTarget::ClampScale(0.0), 0.5);
    SYN_CHECK_EQ(SceneTarget::ClampScale(-3.0), 0.5);
    SYN_CHECK_EQ(SceneTarget::ClampScale(0.5), 0.5);
    SYN_CHECK_EQ(SceneTarget::ClampScale(0.75), 0.75);
    SYN_CHECK_EQ(SceneTarget::ClampScale(1.0), 1.0);
    SYN_CHECK_EQ(SceneTarget::ClampScale(2.5), 1.0);
    SYN_CHECK_EQ(SceneTarget::ClampScale(std::numeric_limits<double>::quiet_NaN()), 1.0);
}

SYN_TEST(SceneTarget, SizeIsRoundedAndNeverZero)
{
    SYN_CHECK_EQ(SceneTarget::ScaledSize(1280, 1.0), 1280u);
    SYN_CHECK_EQ(SceneTarget::ScaledSize(1280, 0.75), 960u);
    SYN_CHECK_EQ(SceneTarget::ScaledSize(1280, 0.5), 640u);
    SYN_CHECK_EQ(SceneTarget::ScaledSize(1000, 0.75), 750u);
    SYN_CHECK_EQ(SceneTarget::ScaledSize(1001, 0.75), 751u);
    SYN_CHECK_EQ(SceneTarget::ScaledSize(3, 0.5), 2u);
    SYN_CHECK_EQ(SceneTarget::ScaledSize(1, 0.5), 1u);
    SYN_CHECK_EQ(SceneTarget::ScaledSize(0, 1.0), 1u);
    SYN_CHECK_EQ(SceneTarget::ScaledSize(1920, 0.1), 960u);
    SYN_CHECK_EQ(SceneTarget::ScaledSize(1920, 9.0), 1920u);
}
