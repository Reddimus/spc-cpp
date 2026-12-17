class SpcCpp < Formula
  desc "Read NOAA Storm Prediction Center outlooks from the terminal or C++"
  homepage "https://github.com/Reddimus/spc-cpp"
  url "https://github.com/Reddimus/spc-cpp/releases/download/v0.4.27/spc-cpp-0.4.27-macos-universal.tar.gz"
  sha256 "ab1edef070d3d3c67aa3c6351b03732bc6f1d8c132756c77cc685ed5b6de98a0"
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
