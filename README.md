# Maid Kyouiku (Việt Hóa) — Android ARM64 Native Port

Bản port native cho Android ARM64 dựa trên mã nguồn mở [`2468785842/krkr2`](https://github.com/2468785842/krkr2) (commit gốc `78d116c98daabc807e7d0a13bc0aa1a23480e9e8`, SDL3 + Vulkan GPU + Oboe Audio) đóng gói dạng **standalone** (APK mỏng ~41 MB + trình tải dữ liệu trong game giống Genshin Impact).

## Tải APK để test ngay
- Tải trực tiếp bản Release tối ưu tại: **[Releases `v1.0.0`](https://github.com/G-Guest200/maid-kyouiku-assets/releases/tag/v1.0.0)**
- Tệp cài đặt: **`MaidKyouiku-1.0.0-arm64-v8a-release.apk`** (SHA-256: `17dacdf660c1fb52d173c34f60cf4f9c5779d5fe5dc2cb2c8e0bdcb354f45973`)
- Mở game sau khi cài để tải tự động 9 gói tài nguyên `.xp3` (~5.26 GB, tự kiểm tra SHA-256 và hỗ trợ resume). Không cần quyền truy cập toàn bộ bộ nhớ, không cần token GitHub.

## Cấu trúc mã nguồn đã chỉnh sửa trong repository này
- `overlay/` — Toàn bộ **52 tệp** đã sửa hoặc thêm mới trên nền `krkr2` (giữ nguyên đúng cấu trúc thư mục của `krkr2` để chép đè trực tiếp):
  - **Giải mã lưu trữ & save game:**
    - `overlay/cpp/core/archive/xp3/Hxv4Archive.{h,cpp}`, `Hxv4EmbeddedMaidKyouiku.h`, `XP3Archive.{h,cpp}`, `ArchiveBase.cpp`, `StorageIntf.{h,cpp}` — giải mã thuần C++20 chuẩn `Hxv4` (XChaCha20-Poly1305, SipHash-2-4, BLAKE2s-256, DripValue VM, 4-layer XOR).
    - `overlay/cpp/plugins/packinone.cpp` — đọc/ghi đầy đủ `TJS/4s0` & `TJS/ns0` (ChaCha8/12/20 + LZ4 streaming + JPEG APP11) tương thích save Windows.
    - `overlay/cpp/plugins/win32dialog.cpp`, `windowEx.cpp`, `maidkyouiku/*` — các plugin tương thích `WIN32Dialog`, `windowEx`, hiệu ứng/DSP và alias.
  - **Tối ưu hiệu năng Android / Vulkan / NEON:**
    - `overlay/cpp/core/host/sdl3/SdlHost.cpp` — bỏ lỗi busy-spin 100% CPU của `SDL_WaitEventTimeout` (SDL 3.4.8) trên Android + khóa nhịp khung hình theo pha.
    - `overlay/cpp/core/visual/backend/sdlgpu/SdlGpu.{h,cpp}` — bỏ GPU->CPU readback vô ích trong `HybridTexture::Update`, tái sử dụng Vulkan upload transfer buffer (`cycle=true`), cache `fillAlphaPipeline` theo batch.
    - `overlay/cpp/plugins/layerExBTOA.cpp` — chuyển `FillAlpha` sang GPU `FillMask`.
    - `overlay/cpp/core/movie/player/KRMovieLayer.{h,cpp}` — tái sử dụng buffer RGBA video và tăng tốc chuyển đổi YUV420P->RGBA bằng ARM64 NEON.
  - **Vỏ Android Standalone (`com.maidkyouiku.vn`):**
    - `overlay/platforms/android/app/src/main/java/org/github/krkr2/standalone/BootstrapActivity.kt` & `GitHubReleaseDownloader.kt` (+ unit test `GitHubReleaseDownloaderTest.kt`).
    - `overlay/platforms/android/app/build.gradle`, `AndroidManifest.xml`, tài nguyên icon/nền tải dữ liệu.
- `patches/krkr2-maidkyouiku-standalone.patch` — bản unified diff của các tệp tracked trong `krkr2`.
- `SHA256SUMS_RELEASE.txt` — mã băm SHA-256 của APK Release và file patch.

## Hướng dẫn tự build lại từ `krkr2`
```bash
git clone https://github.com/2468785842/krkr2.git
cd krkr2
git checkout 78d116c98daabc807e7d0a13bc0aa1a23480e9e8
# Chép đè toàn bộ nội dung thư mục overlay/ vào gốc krkr2
bash platforms/android/gradlew -p platforms/android --no-daemon --max-workers=12 \
  -Pkrkr2.androidAbis=arm64-v8a :app:testReleaseUnitTest :app:assembleRelease
```
