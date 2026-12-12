class SpcCpp < Formula
  desc "Read NOAA Storm Prediction Center outlooks from the terminal or C++"
  homepage "https://github.com/Reddimus/spc-cpp"
  url "https://github.com/Reddimus/spc-cpp/releases/download/v0.4.21/spc-cpp-0.4.21-macos-universal.tar.gz"
  sha256 "814f1721a9870af70357c3fd62ea4fd81857c12e26673a3951fb4debc7863aa3"
  license "MIT"

  depends_on macos: :ventura

  def install
    odie "Requires macOS 13.4 or later" if MacOS.full_version < "13.4"
    prefix.install "bin", "include", "lib", "share"
    pkgshare.install "sample.geojson"
  end

  test do
    output = shell_output("#{bin}/spc-outlook -97.34 37.69 --file #{pkgshare}/sample.geojson")
    assert_equal "Matches: ENH", output.lines.last.chomp
  end
end
