#include "VersionChecker.h"

#include <gtest/gtest.h>

TEST(VersionCheckerTests, CompareVersions)
{
    EXPECT_EQ(VersionChecker::compareVersions("2.6.2", "2.6.2"), 0);
    EXPECT_EQ(VersionChecker::compareVersions("v2.6.2", "2.6.2-release"), 0);
    EXPECT_GT(VersionChecker::compareVersions("2.6.2", "2.6.3"), 0);
    EXPECT_GT(VersionChecker::compareVersions("2.6.2", "v2.7.0"), 0);
    EXPECT_GT(VersionChecker::compareVersions("2.6.9", "3.0.0"), 0);
    EXPECT_LT(VersionChecker::compareVersions("2.6.3", "2.6.2"), 0);
}

TEST(VersionCheckerTests, ParseReleaseJsonWindows)
{
    const QByteArray payload = R"({
        "tag_name": "v2.6.4",
        "html_url": "https://github.com/wxm0394/barrier/releases/tag/v2.6.4",
        "assets": [
            {
                "name": "barrier-2.6.4-windows-x64-setup.exe",
                "browser_download_url": "https://example.invalid/barrier-2.6.4-windows-x64-setup.exe"
            },
            {
                "name": "barrier-2.6.4-linux-x86_64.AppImage",
                "browser_download_url": "https://example.invalid/barrier-2.6.4-linux-x86_64.AppImage"
            },
            {
                "name": "SHA256SUMS.txt",
                "browser_download_url": "https://example.invalid/SHA256SUMS.txt"
            }
        ]
    })";

    ReleaseUpdateInfo info;
    ASSERT_TRUE(VersionChecker::parseReleaseJson(payload, "-windows-x64-setup.exe", info));
    EXPECT_EQ(info.tagName, QStringLiteral("v2.6.4"));
    EXPECT_EQ(info.version, QStringLiteral("2.6.4"));
    EXPECT_EQ(info.assetName, QStringLiteral("barrier-2.6.4-windows-x64-setup.exe"));
    EXPECT_EQ(info.assetUrl, QStringLiteral("https://example.invalid/barrier-2.6.4-windows-x64-setup.exe"));
    EXPECT_EQ(info.checksumsUrl, QStringLiteral("https://example.invalid/SHA256SUMS.txt"));
}

TEST(VersionCheckerTests, ExtractSha256ForAsset)
{
    const QByteArray sums =
        "0fe8eae59f9f6d5e0028396b72f6ae3f38e0dd842062fb7dc7c835092f885b77  barrier-2.6.2-windows-x64-setup.exe\n"
        "16dcab2c5977140de98e8d0d05964ba9a32c170b89e1f8891185a1582c38ba0e *barrier-2.6.2-linux-x86_64.AppImage\n";

    EXPECT_EQ(
        VersionChecker::extractSha256ForAsset(sums, "barrier-2.6.2-windows-x64-setup.exe"),
        QStringLiteral("0fe8eae59f9f6d5e0028396b72f6ae3f38e0dd842062fb7dc7c835092f885b77"));
    EXPECT_EQ(
        VersionChecker::extractSha256ForAsset(sums, "barrier-2.6.2-linux-x86_64.AppImage"),
        QStringLiteral("16dcab2c5977140de98e8d0d05964ba9a32c170b89e1f8891185a1582c38ba0e"));
    EXPECT_TRUE(VersionChecker::extractSha256ForAsset(sums, "missing.exe").isEmpty());
}
