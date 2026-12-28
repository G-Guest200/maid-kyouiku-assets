# Maid Kyouiku (Việt Hóa) — Android ARM64 Native Port

Bản port native cho Android ARM64 dựa trên mã nguồn mở [`2468785842/krkr2`](https://github.com/2468785842/krkr2) (commit gốc `78d116c98daabc807e7d0a13bc0aa1a23480e9e8`, SDL3 + Vulkan GPU + Oboe Audio) đóng gói dạng **standalone** (APK mỏng ~41 MB + trình tải dữ liệu trong game giống Genshin Impact), đã tối ưu cả **hiệu năng Vulkan/NEON** lẫn **giao diện & thao tác cảm ứng trên điện thoại**.

## Tải APK để test ngay
- Tải trực tiếp bản Release mới nhất tại: **[Releases `v1.0.0`](https://github.com/G-Guest200/maid-kyouiku-assets/releases/tag/v1.0.0)**
- Tệp cài đặt: **`MaidKyouiku-1.0.0-arm64-v8a-release.apk`** (SHA-256: `8afb353d8ab2a08ae70d769c556b72662fed16e461608eb8c6f9d61296ef0c94`)
- Mở game sau khi cài để tải tự động 9 gói tài nguyên `.xp3` (~5.26 GB, tự kiểm tra SHA-256 và hỗ trợ resume). Nếu đang cài bản cũ cùng `com.maidkyouiku.vn`, cài đè trực tiếp sẽ giữ nguyên dữ liệu đã tải và file save.

## Cấu trúc mã nguồn đã chỉnh sửa trong repository này
- `overlay/` — Toàn bộ **58 tệp** đã sửa hoặc thêm mới trên nền `krkr2` (giữ nguyên đúng cấu trúc thư mục của `krkr2` để chép đè trực tiếp):
  - **Tối ưu giao diện & thao tác cảm ứng Android (Mới):**
    - `overlay/cpp/core/host/sdl3/SdlHost.{h,cpp}` & `android/NativeHost.cpp` — mở rộng dung sai chạm (`42px`) tránh trượt click khi rung tay trên màn DPI cao, chạm 2 ngón = Chuột phải (ẩn thoại / đóng menu), vuốt dọc 1 hoặc 2 ngón = mở/cuộn Lịch sử thoại (Backlog), và hàng đợi lệnh JNI an toàn luồng.
    - `overlay/platforms/android/app/src/main/java/org/github/krkr2/GameActivity.kt` & `standalone/TouchHudOverlay.kt` — nút Back Android = Chuột phải (không thoát nhầm game), chế độ màn tràn tai thỏ (`SHORT_EDGES`), và thanh **Touch HUD** Jetpack Compose gấp gọn góc trên phải (Auto, Skip, Giữ Tua `Ctrl`, Lịch sử, Nghe lại, Ẩn thoại, Lưu/Tải nhanh, Lưu/Tải, Cài đặt, Tiêu đề, Quay lại, Mẹo cử chỉ) có highlight trạng thái Auto/Skip thời gian thực.
    - `overlay/cpp/core/script/TouchUiOverride.h` & `ScriptMgnIntf.cpp` — tự động chạy ngay sau `AfterInit.tjs` trên Android (không sửa `data.xp3` / `patch.xp3`): bật `SliderLayer.DefaultJumpMode = 1` để chạm-và-kéo trực tiếp mọi thanh trượt Cài đặt, đặt hitbox chắc chắn (`hitThreshold = 0`) cho nút bật, xóa hover bị kẹt sau chạm, sắp lại 6 nút nhanh hộp thoại (`LƯU/TẢI/L.NHANH/T.NHANH/TIÊU ĐỀ/THOÁT`) thành lưới `2×3` rộng rãi (`174×37`), phóng to 9 icon đáy (`1.33×`), phóng to nút Tiêu đề / Hộp thoại xác nhận (`1.2×–1.28×`) và tự phóng to chống đè cho các nút số trang / mũi tên nhỏ trong Save-Load, Option, Backlog.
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
- `patches/krkr2-maidkyouiku-standalone.patch` — bản unified diff của 33 tệp tracked trong `krkr2`.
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
