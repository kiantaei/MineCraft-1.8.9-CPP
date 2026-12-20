# ROADMAP — مسیر کامل شدن «هر قابلیت ماینکرفت» در MineCraft-1.8.9-CPP

این سند نقشه راه نسخه‌های بعدی است. هر فاز روی اسکلت موجود رشد می‌کند و به ترتیب اولویت مرتب شده است. MVP فعلی (فاز 0) شامل اتصال سرور، رندر chunk، فیزیک، چت، هات‌بار و F3 است.

## فاز 1 — تجربه بازی چندنفره پایه
- ✅ **سیستم موجودیت‌ها:** `named_entity_spawn (0x0C)` / `entity_teleport (0x18)` / `rel_entity_move (0x15)` / `entity_look (0x16)` / `move_look (0x17)` / `head_rotation (0x19)` / `entity_destroy (0x13)` / `velocity (0x12)` / `equipment (0x04)` / `metadata (0x1C)` / `collect (0x0D)` — با interpolation روان و bob برای آیتم/اورب. (v0.2)
- ✅ **Tab list:** `player_info (0x38)` کامل (uuid باینری + properties + gamemode + ping) + رندر لیست با Tab. (v0.2)
- ✅ **HUD کامل:** سلامتی (قلب‌ها)، گرسنگی (drumstick ها)، نوار + سطح تجربه از `update_health (0x06)` و `experience (0x1F)`. (v0.2)
- ✅ **آسمان شب/روز:** رنگ آسمان و مه از `time_update (0x03)` با چرخه 24000 تیک vanilla. (v0.2)
- ✅ **پروتکل کامل 1.8.9:** هر 74 پکت S→C پارس/هندل می‌شود (particles، sound، scoreboard، windowها، title، abilities، explosion، world event، update attributes، statistics، NBT کامل و…) + `map_chunk_bulk (0x26)` برای دانلود سریع دنیا. (v0.3)
- ✅ **Hotbar واقعی:** `window_items (0x30)` / `set_slot (0x2F)` → آیتم‌های واقعی سرور در هات‌بار. (v0.3)
- ✅ **Title/Subtitle سرور:** `title (0x45)` با fade/stay/times. (v0.3)
- ✅ **پرواز کریتیو:** دابل-اسپیس toggle مثل vanilla + `abilities (0x39)` از سرور؛ sprint (Ctrl) و sneak (Shift) با `entity_action (0x0B)` به سرور. (v0.3)
- ✅ **CI/Release:** workflow گیت‌هاب — هر push به main برای ویندوز بیلد، هر تگ v* یک Release با zip. (v0.3)
- **رندر بازیکنان دیگر:** مدل بلاکی-شکل (steve از باکس‌ها) با skin؛ فعلاً باکس رنگی placeholder رندر می‌شود.
- **Mining واقعی:** جدول hardness بلاک‌ها + پیشرفت mining با `block_break_animation (0x25)`؛ نگه‌داشتن کلیک چپ با تایمر بر اساس hardness و وضعیت tool.
- **Inventory کلیک‌پذیر:** پنجره‌ی inventory با `window_click (0x0E)` + `open_window (0x2D)`.
- **Respawn/Death screen:** صفحه مرگ + دکمه respawn با `client_command`.

## فاز 2 — دنیا و بلوک‌ها
- **اشکال غیرمکعبی:** slabs، stairs، carpet، snow_layer، fence، pane، door، trapdoor، farmland، chest (collision + meshing بر اساس meta).
- **بلاک‌های بافت‌دار متادار کامل:** rotation برای log/pumpkin/furnace با meta جهت؛ double_plant بالا/پایین؛ block entity textures (`tile_entity_data 0x35` برای chest/sign/...).
- **نور بازمحاسبه‌شده:** انتشار نور هنگام تغییر بلاک (الگوریتم flood-fill vanilla) تا تغییر بلاک‌ها فوراً نور همسایه را اصلاح کند.
- **بایوم‌سنجی:** رنگ تطبیقی grass/leaves بر اساس biome از آرایه biome + جدول رنگ 1.8.
- **آسمان داینامیک:** ✅ رنگ متغیر sky/fog از `time_update` (v0.2). باقی‌مانده: خورشید/ماه، ستاره‌ها، ابرها.

## فاز 3 — انتیتی‌ها و جنگ
- همه انواع spawn (`spawn_entity 0x0E`، `spawn_entity_living 0x0F`، `exp_orb 0x11`، weather 0x2C) + رندر مدل (box-first، بعد model system مشابه ModelBox/Renderer)
- `entity_metadata (0x1C)` برای حالت‌ها (babe sheep، بلاک در دست zombie و...)
- combat: `use_entity (0x02)` attack با hit-vector، knockback، جزئیات انیمیشن
- projectile ها (arrow، snowball) با مسیر فیزیک
- item frame، armor stand، minecart/boat سوار‌شدن (`attach_entity`, `steer_vehicle`)

## فاز 4 — UI کامل بازی
- **Inventory/Crafting:** windows (chest، crafting table، furnace، enchanting) با drag&drop ماوس، `window_click (0x0E)` و `transaction (0x0F)` handshake؛ crafting recipes محلی
- **Pause menu / Options:** فاصله رندر، FOV، sensitivity، GUI scale، fullscreen (F11)، keybind remap
- **Scoreboard/Teams:** `scoreboard_* (0x3B-0x3E)` sidebar و above-head
- **Title/Bossbar/ActionBar:** `title (0x45)` و `chat position 2`
- **نقشه (map item):** `map (0x34)` رندر روی canvas
- **Sign editing:** `open_sign_entity (0x36)` + `update_sign (0x12)`

## فاز 5 — صدا و جلوه‌ها
- **صدا:** OpenAL (مثل vanilla) با `named_sound_effect (0x29)` و `world_event (0x28)`؛ جدول نگاشت event→sound
- **Particles:** `world_particles (0x2A)` + سیستم particle سمت کلاینت (بلاک‌شکستن، splash و...)
- **افکت‌های entity:** `entity_effect (0x1D)` (پوشش رنگ، invisible)، `explosion (0x27)` با particle و shake

## فاز 6 — محتوای سرورمحور و تکمیلی
- weather (rain/thunder از game_state 0x2B + world_event)
- statistics (`statistics 0x37`)، achievements toast
- آیتم‌های NBT کامل (enchants، lore، display name) + tooltip
- worlds متعدد/respawn بین dimension ها (`respawn 0x07` با سوآپ کامل chunk ها)
- resource pack سرور (`resource_pack_send 0x48`): دانلود zip سرور و اعمال موقت

## فاز 7 — کیفیت و پلتفرم
- آنلاین‌مود: Yggdrasil authenticate + `encryption_begin` (AES/CFB8 + shared secret) — نیاز به حساب واقعی کاربر؛ بعد از آن join به هر سرور vanilla ممکن می‌شود
- BungeeCord/Velocity compatibility (brand، forwarding)
- بهبود کارایی: greedy meshing اختیاری، multi-thread meshing، frustum per-section tighter، occlusion culling، multithreaded command recording
- ماک سرور را به fixture های unit-test برای هر پکت تبدیل کن (CI با GitHub Actions)
- macOS (MoltenVK) + کنترلر گیم‌پد + تورکش ترجمه کامل فارسی UI

## خارج از نقشه راه (عمداً)
- هرگونه کپی از کد، تکسچر یا صدای Mojang — همه چیز clean-room از مستندات عمومی (protocol specs) نوشته می‌شود.
