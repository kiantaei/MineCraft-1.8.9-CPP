# MineCraft-1.8.9-CPP

کلاینت Minecraft 1.8.9 که از صفر با **C++17 و Vulkan** نوشته شده — بدون هیچ کپی‌برداری از کد یا asset های Mojang.

- **پروتکل:** Minecraft 1.8 / 1.8.8 / 1.8.9 (protocol **47**) — **همه 74 پکت S→C و 26 پکت C→S** پیاده‌سازی/پارس می‌شوند
- **مد اتصال:** Offline-mode (سرورهایی که احراز هویت Mojang نمی‌خواهند)
- **رندر:** Vulkan خالص (بدون GLFW/GLM/STB-external — فقط هدرهای public-domain داخل `third_party/`)
- **پلتفرم هدف:** Windows (روی Linux هم بیلد و تست می‌شود)
- **CI/Release:** هر push به `main` روی GitHub Actions برای ویندوز بیلد می‌شود؛ تگ `v*` یک Release با فایل zip قابل‌دانلود می‌سازد.

## وضعیت فعلی (v0.3)

| بخش | وضعیت |
|---|---|
| اتصال به سرور 1.8.9 (handshake → login → play) | ✅ تست‌شده end-to-end |
| فشرده‌سازی zlib + رمزگشایی chunk های 1.8 (تکی + **Bulk**) | ✅ تست‌شده |
| Keep-alive، چت، موقعیت 20Hz، teleport، سلامتی | ✅ تست‌شده |
| **تمام پکت‌های Play state 1.8.9** (74 عدد S→C): entities، chunkها، پنجره‌ها، تیترها، scoreboard، particles، sound، abilities، NBT و… | ✅ |
| رندر chunk با face-culling + Ambient Occlusion + نور | ✅ |
| فیزیک vanilla (گرانش 0.08، پرش 0.42، شنا، auto-step، **پرواز کریتیو دابل-اسپیس، sprint×1.3، sneak×0.3**) | ✅ تست‌شده |
| چت با کدهای رنگ § و فونت یونیکد (فارسی، بدون shaping) | ✅ |
| هات‌بار با **آیتم‌های واقعی از Window Items/Set Slot**، F3، کراس‌هیر | ✅ |
| موجودیت‌ها: بازیکنان/موب‌ها/آیتم افتاده/اورب XP (spawn، حرکت روان، destroy) | ✅ تست‌شده |
| HUD کامل: سلامتی، گرسنگی، نوار تجربه + سطح + **Title/Subtitle سرور** | ✅ |
| لیست بازیکنان با TAB (نام + ping از player_info) | ✅ |
| شب و روز: رنگ آسمان/مه از Time Update | ✅ |
| sprint/sneak به سرور (Entity Action) + Player Abilities (پرواز) | ✅ |
| مدل واقعی انسان/موب (skin/mesh) | ❌ نقشه راه |
| کاشتن/شکستن با پیشرفت واقعی mining | ❌ نقشه راه (فعلاً creative-style) |
| آنلاین‌مود (احراز هویت Mojang + encryption) | ❌ طبق انتخاب شما، خارج از MVP |

**تست‌ها:** `bash tests/run_tests.sh build/minecraft-cpp` — یک سرور ماک 1.8.9 (Python) اجرا می‌کند و کل مسیر پروتکل (از جمله bulk chunks، window items، title، abilities، entity actions) را با کلاینت headless راستی‌آزمایی می‌کند (`ALL-TESTS-OK`). تست CPU بدون GPU: `minecraft-cpp --selftest`.

## دانلود بازی آماده (ویندوز)

به صفحه **[Releases](https://github.com/kiantaei/MineCraft-1.8.9-CPP/releases)** بروید، فایل `MineCraft-1.8.9-CPP-windows-v*.zip` را دانلود و extract کنید و `minecraft-cpp.exe` را اجرا کنید. هر تگ `v*` به‌صورت خودکار توسط GitHub Actions (`.github/workflows/windows-release.yml`) بیلد و منتشر می‌شود.

## بیلد روی Windows (هدف اصلی)

1. **Visual Studio 2022** (با workload «Desktop development with C++»)
2. **Vulkan SDK** از [vulkan.lunarg.com](https://vulkan.lunarg.com/) نصب کنید (شامل glslangValidator برای کامپایل شیدرها)
3. CMake 3.16+

```bat
cd MineCraft-1.8.9-CPP
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

خروجی: `build\Release\minecraft-cpp.exe` (پوشه `assets\` کنار exe کپی می‌شود).

## بیلد روی Linux

```bash
sudo apt install build-essential cmake libvulkan-dev glslang-tools libx11-dev
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

## اجرا

```bash
# pinging سرور (MOTD، نسخه، تعداد بازیکن)
minecraft-cpp --ping play.example.com:25565

# ورود به سرور offline-mode
minecraft-cpp --server 127.0.0.1:25565 --name Steve --distance 8

# با resource pack (توضیح در بخش بعد)
minecraft-cpp --server my.server.net --name Alex --pack resourcepacks/my_pack.zip
```

### کلیدها

| کلید | عملکرد |
|---|---|
| `WASD` | حرکت، `Space` پرش، `Shift` راه‌رفتن آهسته، `Ctrl` دویدن |
| کلیک چپ | شکستن بلاک (پکت‌های digging)، کلیک راست کاشتن |
| `T` / `/` | چت، `Enter` ارسال، `Esc` خروج از چت |
| `1..9` + چرخ ماوس | انتخاب اسلات هات‌بار |
| `F3` | صفحه debug، `[` `]` فاصله رندر |
| `TAB` (نگه‌دار) | لیست بازیکنان آنلاین (نام + ping) |
| کلیک در بازی | قفل نشانگر ماوس، `Esc` آزادسازی |

## تکسچرها (Resource Pack)

این پروژه **هیچ asset ای از Mojang ندارد**. تکسچرها از یک Resource Pack که خودتان تأمین می‌کنید خوانده می‌شود:

- فایل `.zip` پک را در پوشه `resourcepacks/` بگذارید و با `--pack` بدهید، یا
- یک پک استخراج‌شده (پوشه) را با `--pack path/to/dir` بدهید.

انتظار می‌رود ساختار استاندارد 1.8 باشد: `assets/minecraft/textures/blocks/*.png`، `font/ascii.png`، `font/unicode_page_XX.png`، `font/glyph_sizes.bin`، `ui/widgets.png`.

**بدون پک هم بازی کامل کار می‌کند:** تکسچر رویه‌ای (procedural) برای هر بلاک و فونت داخلی 5×7 ساخته می‌شود. برای پک legal می‌توانید از پک‌های رایگان سازگار 1.8 (مثل Faithful 1.8) یا فایل assets نسخهٔ خودتان استفاده کنید — به هر حال توزیع این assetها در این ریپو انجام نمی‌شود.

## معماری کد

```
src/
├── core/     buffer (VarInt/VarLong/Position)، math، json، zip، log، util
├── net/      socket چندسکویی، zlib (puff)، کلاینت پروتکل 47 با state machine و thread جدا
├── world/    chunk.h (layout 1.8: sections 16×16×16 + nibble light) ، world.h (thread-safe + versioned mesh cache) ، entities.cpp/h (سیستم موجودیت‌ها)
├── physics/  player.cpp — ثابت‌های vanilla: gravity .08 / drag .98 / friction .91 / jump .42 / swim
├── render/   vkcontext (device/swapchain/2-subpass)، mesher (AO+light)، atlas (pack zip→png→atlas)، renderer، text
├── ui/       UiDrawList + TextRenderer (§ codes، فونت یونیکد lazy)، hud (هات‌بار/چت/F3)
├── platform/ window_win32.cpp / window_x11.cpp (پنجره + ورودی + Vulkan surface)
└── app/      game.cpp (حلقه 20TPS + رندر هر فریم، headless, selftest)، main.cpp (CLI)
assets/shaders/  chunk.vert/frag، ui.vert/frag + spv های کامپایل‌شده
tests/           mock_server.py (سرور کامل 1.8.9 در Python) + run_tests.sh
```

### نکات فنی پروتکل 47 (برای توسعه‌دهنده)

- فریم: `VarInt length` (+ `VarInt unpackedSize` + zlib وقتی compression فعال است؛ بسته‌های کوچک‌تر از threshold با prefix=0 خام ارسال می‌شوند)
- Position بیت‌فیلد: `x:26 signed | y:12 signed | z:26 signed`
- `Set Compression` هم در login (0x03) و هم در play (0x46) ممکن است بیاید
- Chunk 1.8: هر سکشن 10240 بایت (ids 4096 + meta 2048 + blockLight 2048 + skyLight 2048) و **دیتای chunk خودش جدا zlib است**؛ unload یعنی `groundUp=true` با mask=0
- چون کلاینت هیچ‌وقت بسته بزرگ‌تر از threshold نمی‌فرستد، deflate لازم نیست (puff فقط inflate دارد)

## لایسنس

کد: MIT (فایل LICENSE). وابستگی‌های داخل `third_party/`: puff.c و stb_image.h هر دو public domain / dual-licensed.
