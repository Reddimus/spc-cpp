class SpcCpp < Formula
  desc "Read NOAA Storm Prediction Center outlooks from the terminal or C++"
  homepage "https://github.com/Reddimus/spc-cpp"
  url "https://github.com/Reddimus/spc-cpp/releases/download/v0.4.28/spc-cpp-0.4.28-macos-universal.tar.gz"
  sha256 "2a88270c1ab629cd934eb58d2fbfa1b70e3c3d5c135f518f8f5748aff81a13f8"
  license "MIT"

  depends_on macos: :ventura

  def install
    odie "Requires macOS 13.4 or later" if MacOS.full_version < "13.4"
    prefix.install "bin", "include", "lib", "share"
    pkgshare.install "sample.geojson", "day4.geojson"
  end

  test do
    output = shell_output("#{bin}/spc-outlook -97.34 37.69 --file #{pkgshare}/sample.geojson")
    assert_equal "Matches: ENH", output.lines.last.chomp
    day4 = shell_output("#{bin}/spc-static-feed #{pkgshare}/day4.geojson")
    assert_match "15% contour over Tulsa", day4
  end
end
