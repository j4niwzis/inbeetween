import std;
import inbetween.arm;

namespace {
// The CLI streams a frame at a time. Convert only one scanline to the
// character type used by the output stream.
bool write_frame(const ib::Frame &frame, std::ostream &out) {
  std::array<char, ib::width * 4> row;
  for (int y = 0; y < ib::height; ++y) {
    auto first = frame.rgba.begin() + y * row.size();
    std::ranges::transform(first, first + row.size(), row.begin(), [](auto byte) { return std::bit_cast<char>(byte); });
    if (!out.write(row.data(), row.size())) return false;
  }
  return true;
}
} // namespace

int main(int argc, char **argv) {
  for (int i = 0; i < (argc == 1 ? ib::frames : 1); ++i) {
    int frame = argc > 1 ? std::atoi(argv[1]) : i;
    float bend = argc > 2 ? std::atof(argv[2]) : ib::angle(frame);
    float yaw = argc > 3 ? std::atof(argv[3]) : (frame - 24) * 3.75f;
    float pitch = argc > 4 ? std::atof(argv[4]) : 8;
    int mask = argc > 5 ? std::atoi(argv[5]) : 1;
    if (!write_frame(ib::render(frame, bend, yaw, pitch, mask), std::cout)) return 1;
  }
}
