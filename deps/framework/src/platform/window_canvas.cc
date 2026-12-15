// SPDX-License-Identifier: AGPL-3.0-only
// skiff.platform.window:canvas -- What the window draws on: OpenGL, hardware or emulated, or Skia's software renderer.
export module skiff.platform.window:canvas;

import std;
import sdl;
import splice.bytes;
import splice;
import skia;
import skiff.paint;
import skiff.scene;
import skiff.platform.events;
import skiff.platform.fonts;
import skiff.platform.clipboard;
import skiff.platform.dialogs;
import :input;

export namespace skiff::platform::window {
namespace detail {

// What draws: a GL context and Skia's context over it, or nothing of the
// GPU and a surface in memory.
// What draws OpenGL: a graphics card, or the processor pretending to be one
// -- Mesa's llvmpipe or softpipe, SwiftShader -- where Skia's own software
// renderer is much the faster. Read once from the driver's name.
namespace gl_kind {
struct hardware {};
struct emulated {};
}  // namespace gl_kind
using gl_kind_t = spl::variant<gl_kind::hardware, gl_kind::emulated>;
inline gl_kind_t gl_kind_of(std::string_view renderer) {
  for (const std::string_view emulator : {"llvmpipe", "softpipe", "SwiftShader", "Software Rasterizer"})
    if (renderer.contains(emulator))
      return gl_kind::emulated{};
  return gl_kind::hardware{};
}
// Said at the start, where it is seen: which renderer drawing got. And
// whether GL is kept: emulated on the processor, Skia's own software
// renderer draws much the faster, and the window is drawn with it instead.
inline bool keep_gl_renderer(const std::string& name) {
  const std::string_view renderer = name.empty() ? std::string_view("unknown") : std::string_view(name);
  std::println(std::cerr, "[render] OpenGL renderer: {}", renderer);
  return spl::visit(spl::overloaded{[](gl_kind::hardware) { return true; },
                                          [](gl_kind::emulated) {
                                            std::println(std::cerr,
                                                         "[render] OpenGL is emulated on the processor here: drawn "
                                                         "with Skia's software renderer instead");
                                            return false;
                                          }},
                       gl_kind_of(renderer));
}
// What the window's own pixels are, as Skia reads them: by their bytes'
// order, as SDL names it -- not Skia's N32, which is another order on
// another platform. Nothing, where Skia cannot draw into them as they are.
inline std::optional<skia::SkColorType> colour_type_of(sdl::SDL_PixelFormat format) {
  switch (format) {
    case sdl::SDL_PIXELFORMAT_XRGB8888:
    case sdl::SDL_PIXELFORMAT_ARGB8888:
      return skia::kBGRA_8888_SkColorType;
    case sdl::SDL_PIXELFORMAT_XBGR8888:
    case sdl::SDL_PIXELFORMAT_ABGR8888:
      return skia::kRGBA_8888_SkColorType;
    default:
      return std::nullopt;
  }
}

#if defined(SK_GANESH)
// The GPU programs Skia compiled, kept on the disk between runs: each in a
// file named by its key, the key itself first in it -- read back only where
// it is the same key. Compiled again at every run, the first frame of each
// kind of drawing a page brought waited on the GPU driver for it: a phone
// stood still a second as a page with fields and switches first came in
// over a fading dialog. Skia asks for them through its own class
// (GrContextOptions::PersistentCache), subclassed here as its API wants.
class program_cache final : public skia::GrContextOptions::PersistentCache {
 public:
  explicit program_cache(std::filesystem::path dir) : dir_(std::move(dir)) {}
  skia::Sp<skia::SkData> load(const skia::SkData& key) override {
    const auto kept = spl::bytes::file_text(this->path_of(key));
    const std::string wanted = text_of(key);
    if (!kept || !kept->starts_with(wanted))
      return nullptr;
    // Skia copies what it is given: a pointer to the text's bytes, as its
    // C-style API takes them.
    return skia::SkData::MakeWithCopy(kept->data() + wanted.size(), kept->size() - wanted.size());
  }
  void store(const skia::SkData& key, const skia::SkData& data) override {
    std::error_code ignored;
    std::filesystem::create_directories(dir_, ignored);
    std::ofstream out(this->path_of(key), std::ios::binary | std::ios::trunc);
    out << text_of(key) << text_of(data);
  }

 private:
  // Its bytes, their count first: no key read as the start of another.
  static std::string text_of(const skia::SkData& data) {
    return std::format("{}:", data.size()) + (std::ranges::subrange(data.bytes(), data.bytes() + data.size()) |
                                             std::views::transform([](std::uint8_t one) { return static_cast<char>(one); }) |
                                             std::ranges::to<std::string>());
  }
  std::filesystem::path path_of(const skia::SkData& key) const {
    const std::uint64_t hash = std::ranges::fold_left(std::ranges::subrange(key.bytes(), key.bytes() + key.size()), 1469598103934665603ull,
                                                      [](std::uint64_t so_far, std::uint8_t one) { return (so_far ^ one) * 1099511628211ull; });
    return dir_ / std::format("{:016x}", hash);
  }
  std::filesystem::path dir_;
};
#endif

class canvas_target {
 public:
  // `programs`: where the GPU programs compiled are kept between runs; none
  // kept where it is empty.
  canvas_target(sdl::SDL_Window* window, bool software, std::string programs = {}) : window_(window) {
#if defined(SK_GANESH)
    if (!programs.empty())
      programs_ = std::make_unique<program_cache>(std::move(programs));
#endif
    // GL where the Skia has Ganesh -- its own define says -- and the window
    // was made for it.
#if defined(SK_GANESH)
    if (!software && (sdl::SDL_GetWindowFlags(window) & sdl::kWindowOpengl)) {
      gl_ = sdl::SDL_GL_CreateContext(window);
      if (gl_) {
        sdl::SDL_GL_MakeCurrent(window, gl_);
        sdl::SDL_GL_SetSwapInterval(1);
        auto interface = skia::GrGLMakeNativeInterface();
        if (!interface)
          interface = skia::GrGLMakeAssembledInterface(nullptr, [](void*, const char name[]) -> skia::GrGLFuncPtr {
            // The one cast a C API asks for: a loader gives
            // every GL function as one pointer type, Skia takes another.
            return reinterpret_cast<skia::GrGLFuncPtr>(sdl::SDL_GL_GetProcAddress(name));
          });
        // Asked of the context SDL made, through SDL's own loader: Skia's
        // native interface goes through GLX's, which answers nothing for a
        // context made through EGL (Wayland, GLES) -- the renderer said
        // "unknown" while drawing went on.
        using get_string_t = const unsigned char* (*)(unsigned int);
        // As above: the loader's one pointer type, made the function's.
        const auto get_string = reinterpret_cast<get_string_t>(sdl::SDL_GL_GetProcAddress("glGetString"));
        const bool kept = keep_gl_renderer(
            get_string ? spl::bytes::text_of_terminated(get_string(0x1F01 /* GL_RENDERER */))
            : interface && interface->fFunctions.fGetString
                ? spl::bytes::text_of_terminated(interface->fFunctions.fGetString(0x1F01 /* GL_RENDERER */))
                : std::string());
        if (interface && kept)
          context_ = this->made(std::move(interface));
      }
      if (!context_ && gl_) {
        sdl::SDL_GL_DestroyContext(gl_);
        gl_ = nullptr;
      }
    }
#else
    (void)software;
#endif
    if (!this->on_gpu())
      std::println(std::cerr, "[render] Skia software renderer");
  }
  [[nodiscard]] bool on_gpu() const {
#if defined(SK_GANESH)
    return context_ != nullptr;
#else
    return false;
#endif
  }
  canvas_target(const canvas_target&) = delete;
  canvas_target& operator=(const canvas_target&) = delete;
  ~canvas_target() {
    surface_.reset();
#if defined(SK_GANESH)
    if (context_)
      context_->abandonContext();
    context_.reset();
    if (gl_)
      sdl::SDL_GL_DestroyContext(gl_);
#endif
  }

  // SDL can replace a lost EGL context while the activity resumes. Discard
  // Skia's resources from the old context and adopt the replacement.
  void recover_graphics() {
#if defined(SK_GANESH)
    if (!gl_) return;
    if (context_) context_->abandonContext();
    surface_.reset();
    context_.reset();
    const auto restored = sdl::SDL_GL_GetCurrentContext();
    if (gl_ != restored) sdl::SDL_GL_DestroyContext(gl_);
    gl_ = restored;
    if (gl_) {
      auto interface = skia::GrGLMakeAssembledInterface(nullptr, [](void*, const char name[]) -> skia::GrGLFuncPtr {
        return reinterpret_cast<skia::GrGLFuncPtr>(sdl::SDL_GL_GetProcAddress(name));
      });
      if (interface) context_ = this->made(std::move(interface));
    }
    if (!context_ && gl_) {
      sdl::SDL_GL_DestroyContext(gl_);
      gl_ = nullptr;
    }
    width_ = height_ = 0;
    fresh_ = true;
    gl_damage_fresh_ = true;
#endif
  }

  // A surface of the window's size in pixels, made again when it changes.
  // Its GL context made current first: another window's drawing -- a
  // notification's, through SDL's window surface, which SDL may accelerate
  // with a GL context of its own -- leaves that one current, and the window
  // then drew into nothing it shows.
  skia::SkSurface* surface() {
#if defined(SK_GANESH)
    if (gl_)
      sdl::SDL_GL_MakeCurrent(window_, gl_);
#endif
    // In software, Skia draws straight into the window's own pixels where
    // they are laid out as its own are: no copy of the frame at each present,
    // and they stay from one frame to the next -- the kept frame themselves.
    if (!this->on_gpu()) {
      sdl::SDL_Surface* shown = sdl::SDL_GetWindowSurface(window_);
      const auto colour_type = shown ? colour_type_of(shown->format) : std::nullopt;
      if (shown && shown->pixels && colour_type) {
        if (!direct_ || shown != shown_ || shown->pixels != shown_pixels_ || shown->w != width_ || shown->h != height_) {
          surface_ = skia::WrapPixels(skia::SkImageInfo::Make(shown->w, shown->h, *colour_type, skia::kPremul_SkAlphaType),
                                      shown->pixels, static_cast<std::size_t>(shown->pitch));
          shown_ = shown;
          shown_pixels_ = shown->pixels;
          width_ = shown->w;
          height_ = shown->h;
          direct_ = surface_ != nullptr;
          fresh_ = true;
          presents_fresh_ = true;
        }
        if (direct_)
          return surface_.get();
      }
      if (direct_) {
        direct_ = false;
        surface_.reset();
      }
    }
    int width = 0, height = 0;
    sdl::SDL_GetWindowSizeInPixels(window_, &width, &height);
    if (surface_ && width == width_ && height == height_)
      return surface_.get();
    width_ = width;
    height_ = height;
    gl_damage_fresh_ = true;
    surface_.reset();
    if (width <= 0 || height <= 0)
      return nullptr;
#if defined(SK_GANESH)
    if (context_) {
      skia::GrGLFramebufferInfo info;
      info.fFBOID = 0;
      info.fFormat = skia::kGlRgba8;
      auto target = skia::MakeGL(width, height, 0, 8, info);
      surface_ = skia::WrapBackendRenderTarget(context_.get(), target, skia::kBottomLeft_GrSurfaceOrigin,
                                               skia::kRGBA_8888_SkColorType, nullptr, nullptr);
      return surface_.get();
    }
#endif
    surface_ = skia::Raster(skia::SkImageInfo::MakeN32Premul(width, height));
    return surface_.get();
  }

  // Shown in step with the screen's refresh, or as soon as drawn.
  void set_vsync(bool on) {
#if defined(SK_GANESH)
    if (gl_)
      sdl::SDL_GL_SetSwapInterval(on ? 1 : 0);
#else
    (void)on;
#endif
  }

  // Whether what is drawn stays in the window's pixels from frame to frame;
  // and whether they are new since last asked -- to be painted whole.
  [[nodiscard]] bool keeps_pixels() const noexcept { return direct_; }
  [[nodiscard]] bool take_fresh() noexcept { return std::exchange(fresh_, false); }

  // On OpenGL with sel4wm: compute the 16x16-aligned damage rectangles needed
  // for the current rotating backbuffer (using SEL4WM_GL_GetBufferAge and the
  // history of recent frames), pass them to SEL4WM_GL_SetDamage, and return
  // them so the caller only blits those tiles from kept_frame. Returns nullopt
  // when the full frame must be blitted.
  std::optional<std::vector<skia::SkIRect>> prepare_gl_damage(std::span<const skia::SkIRect> parts, bool full) {
#if defined(SK_GANESH) && __has_include(<SDL3/SDL_sel4wm.h>)
    if (!context_ || direct_)
      return std::nullopt;
    static const bool is_sel4wm = [] {
      const char* driver = sdl::SDL_GetCurrentVideoDriver();
      return driver && std::string_view(driver) == "sel4wm";
    }();
    if (!is_sel4wm)
      return std::nullopt;
    if (std::exchange(gl_damage_fresh_, false))
      gl_presented_.clear();
    const int w = width_, h = height_;
    if (w <= 0 || h <= 0)
      return std::nullopt;
    auto align_tile = [w, h](const skia::SkIRect& r) -> skia::SkIRect {
      const int x0 = std::max(0, r.fLeft & ~15);
      const int y0 = std::max(0, r.fTop & ~15);
      const int x1 = std::min(w, (r.fRight + 15) & ~15);
      const int y1 = std::min(h, (r.fBottom + 15) & ~15);
      return x1 > x0 && y1 > y0 ? skia::SkIRect::MakeLTRB(x0, y0, x1, y1) : skia::SkIRect::MakeEmpty();
    };
    auto join_irect = [](const skia::SkIRect& a, const skia::SkIRect& b) -> skia::SkIRect {
      return skia::SkIRect::MakeLTRB(std::min(a.fLeft, b.fLeft), std::min(a.fTop, b.fTop),
                                     std::max(a.fRight, b.fRight), std::max(a.fBottom, b.fBottom));
    };
    std::vector<skia::SkIRect> current;
    if (!full && !parts.empty()) {
      current.reserve(parts.size());
      for (const skia::SkIRect& p : parts) {
        const skia::SkIRect aligned = align_tile(p);
        if (!aligned.isEmpty())
          current.push_back(aligned);
      }
    }
    const int age = sdl::SEL4WM_GL_GetBufferAge(window_);
    bool do_full = full || current.empty() || age <= 0 || static_cast<std::size_t>(age - 1) > gl_presented_.size();
    std::vector<skia::SkIRect> combined;
    if (!do_full) {
      combined = current;
      const std::size_t need = static_cast<std::size_t>(age - 1);
      for (std::size_t i = gl_presented_.size() - need; i < gl_presented_.size(); ++i) {
        if (!gl_presented_[i]) {
          do_full = true;
          break;
        }
        combined.insert(combined.end(), gl_presented_[i]->begin(), gl_presented_[i]->end());
      }
    }
    if (full || current.empty())
      gl_presented_.push_back(std::nullopt);
    else
      gl_presented_.push_back(std::move(current));
    while (gl_presented_.size() > 4)
      gl_presented_.pop_front();
    if (do_full) {
      sdl::SEL4WM_GL_SetDamage(window_, nullptr, 0);
      return std::nullopt;
    }
    std::vector<skia::SkIRect> merged;
    for (const skia::SkIRect& r : combined) {
      bool joined = false;
      for (skia::SkIRect& m : merged) {
        if (r.fLeft <= m.fRight && r.fRight >= m.fLeft && r.fTop <= m.fBottom && r.fBottom >= m.fTop) {
          m = join_irect(m, r);
          joined = true;
          break;
        }
      }
      if (!joined)
        merged.push_back(r);
    }
    if (merged.size() > 16) {
      skia::SkIRect bbox = merged.front();
      for (std::size_t i = 1; i < merged.size(); ++i)
        bbox = join_irect(bbox, merged[i]);
      merged = {bbox};
    }
    long long area = 0;
    for (const skia::SkIRect& r : merged)
      area += static_cast<long long>(r.width()) * r.height();
    if (area * 100 >= static_cast<long long>(w) * h * 85) {
      sdl::SEL4WM_GL_SetDamage(window_, nullptr, 0);
      return std::nullopt;
    }
    std::vector<sdl::SDL_Rect> sdl_rects;
    sdl_rects.reserve(merged.size());
    for (const skia::SkIRect& r : merged)
      sdl_rects.push_back(sdl::SDL_Rect{r.fLeft, r.fTop, r.width(), r.height()});
    sdl::SEL4WM_GL_SetDamage(window_, sdl_rects.data(), static_cast<int>(sdl_rects.size()));
    return merged;
#else
    (void)parts;
    (void)full;
    return std::nullopt;
#endif
  }

  // What was drawn, shown: where the window keeps its pixels, only the
  // parts said -- all of it where none are.
  //
  // Only what changed is in the window's pixels anew, but a driver may show
  // them through buffers of its own, turn about (the system on seL4's
  // sel4wm: its scanout buffers, the window's pixels copied into the next at
  // each update). Given only this frame's parts, the buffer shown next held
  // the frame before last there: a message sent stood in the timeline and
  // out of it, its text in the field and not, as the caret blinked -- each
  // blink a present of the caret alone, into the other buffer. So each
  // present says what changed over the last few presents too, as many as
  // such a driver has buffers; one of them whole, all of it.
  void present(std::span<const skia::SkIRect> parts = {}) {
    if (!surface_)
      return;
    if (direct_) {
      if (std::exchange(presents_fresh_, false))
        presented_.clear();
      if (parts.empty()) {
        sdl::SDL_UpdateWindowSurface(window_);
        this->presented(std::nullopt);
        return;
      }
      std::vector<sdl::SDL_Rect> rects;
      rects.reserve(parts.size());
      for (const skia::SkIRect& one : parts)
        if (!one.isEmpty())
          rects.push_back(sdl::SDL_Rect{one.fLeft, one.fTop, one.width(), one.height()});
      if (rects.empty())
        return;
      // What the buffers turned through since hold of it: what each of the
      // last presents changed; one whole, or none known yet, all of it.
      std::vector<sdl::SDL_Rect> shown = rects;
      bool whole = presented_.size() + 1 < kTurnedBuffers;
      for (const auto& before : presented_) {
        if (!before) {
          whole = true;
          break;
        }
        shown.insert(shown.end(), before->begin(), before->end());
      }
      this->presented(std::move(rects));
      if (whole) {
        sdl::SDL_UpdateWindowSurface(window_);
        return;
      }
      sdl::SDL_UpdateWindowSurfaceRects(window_, shown.data(), static_cast<int>(shown.size()));
      return;
    }
#if defined(SK_GANESH)
    if (context_) {
      context_->flushAndSubmit(surface_.get());
      sdl::SDL_GL_SwapWindow(window_);
      return;
    }
#endif
    sdl::SDL_Surface* shown = sdl::SDL_GetWindowSurface(window_);
    if (!shown)
      return;
    // Read out as SDL's ARGB8888 -- Skia's BGRA, the same bytes in the same
    // order on a little-endian machine -- and converted to the window's.
    const auto info = skia::SkImageInfo::Make(width_, height_, skia::kBGRA_8888_SkColorType, skia::kPremul_SkAlphaType);
    const std::size_t pitch = static_cast<std::size_t>(width_) * 4;
    // Not zeroed: every byte is written by the read.
    const auto pixels = std::make_unique_for_overwrite<std::byte[]>(pitch * static_cast<std::size_t>(height_));
    if (!surface_->readPixels(info, pixels.get(), pitch, 0, 0))
      return;
    sdl::SDL_ConvertPixels(width_, height_, sdl::SDL_PIXELFORMAT_ARGB8888, pixels.get(), static_cast<int>(pitch),
                      shown->format, shown->pixels, shown->pitch);
    sdl::SDL_UpdateWindowSurface(window_);
  }

 private:
#if defined(SK_GANESH)
  // The context, its compiled programs kept where they are asked to be.
  template <class Interface> skia::Sp<skia::GrDirectContext> made(Interface interface) {
    skia::GrContextOptions options;
    if (programs_) {
      options.fPersistentCache = programs_.get();
      options.fShaderCacheStrategy = skia::GrContextOptions::ShaderCacheStrategy::kBackendBinary;
    }
    auto context = skia::MakeGL(std::move(interface), options);
    if (context) {
      if (const std::size_t bytes = gpu_cache_bytes(); bytes != 0)
        context->setResourceCacheLimit(bytes);
    }
    return context;
  }
  // What Skia keeps on the GPU between frames -- pictures, glyphs, layers --
  // is 256 MiB by its default: on a board whose graphics memory is less
  // (the system on seL4's Mali-400: some 48 MiB for its windows) it kept all
  // of it, and the next buffer found none (mux faulted). SKIFF_GPU_CACHE_MB
  // says how much; on the system on seL4 (SDL's sel4wm), 16 MiB unless it
  // says; elsewhere Skia's own (0 here).
  static std::size_t gpu_cache_bytes() {
    if (const char* said = std::getenv("SKIFF_GPU_CACHE_MB")) {
      char* end = nullptr;
      const unsigned long mib = std::strtoul(said, &end, 10);
      if (end != said && mib > 0 && mib < 4096)
        return static_cast<std::size_t>(mib) << 20;
    }
    const char* driver = sdl::SDL_GetCurrentVideoDriver();
    return driver && std::string_view(driver) == "sel4wm" ? std::size_t{16} << 20 : 0;
  }
#endif
  sdl::SDL_Window* window_;
#if defined(SK_GANESH)
  sdl::SDL_GLContext gl_ = nullptr;
  // Before the context: let go of after the context that uses it.
  std::unique_ptr<program_cache> programs_;
  skia::Sp<skia::GrDirectContext> context_;
#endif
  skia::Sp<skia::SkSurface> surface_;
  int width_ = 0, height_ = 0;
  // The window's own pixels drawn into, and which: a surface SDL makes
  // again, or moves, is wrapped again -- and painted whole.
  sdl::SDL_Surface* shown_ = nullptr;
  void* shown_pixels_ = nullptr;
  bool direct_ = false;
  bool fresh_ = true;
  bool gl_damage_fresh_ = true;
  std::deque<std::optional<std::vector<skia::SkIRect>>> gl_presented_;
  // The buffers a driver may turn through behind the window's pixels; and
  // what the last presents changed -- each, or all of it (nullopt) --
  // newest last, as many as there are of those buffers but one.
  static constexpr std::size_t kTurnedBuffers = 3;
  std::deque<std::optional<std::vector<sdl::SDL_Rect>>> presented_;
  // The window's pixels new: what the presents changed before, gone with them.
  bool presents_fresh_ = true;
  void presented(std::optional<std::vector<sdl::SDL_Rect>> rects) {
    presented_.push_back(std::move(rects));
    while (presented_.size() + 1 > kTurnedBuffers)
      presented_.pop_front();
  }
};

}  // namespace detail
}  // namespace skiff::platform::window
