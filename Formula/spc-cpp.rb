class SpcCpp < Formula
  desc "Read NOAA Storm Prediction Center outlooks from the terminal or C++"
  homepage "https://github.com/Reddimus/spc-cpp"
  url "https://github.com/Reddimus/spc-cpp/releases/download/v0.4.25/spc-cpp-0.4.25-macos-universal.tar.gz"
  sha256 "4fa2be5be2ff0d43d60953cc80b104ddad5a55d3a771d82220ea139c6cae0c4d"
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
