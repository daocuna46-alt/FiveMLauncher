# FiveM Launcher (C++)

Launcher 1-click connect vao server FiveM. Tu tim FiveM.exe, neu chua cai thi mo trang tai.

## Bypass Rockstar / Social Club
Launcher chay truc tiep `FiveM.exe` (CitizenFX) voi `+connect <server>`.
FiveM da patch GTA5 de **khong can dang nhap Rockstar** - vao game ngay.
Tai khoan (acc) dang nhap **trong game** (launcher in-game), moi acc khac nhau.

## Build local (Windows, co MSVC)
```
cmake -S . -B build -A x64
cmake --build build --config Release
```
Exe: `build/Release/FiveMLauncher.exe`

## Build qua GitHub Actions (khuyen nghi)
1. Tao repo GitHub, push toan bo thu muc nay
2. Actions tab -> **Build Launcher** -> Run workflow
3. Tai artifact `FiveMLauncher.exe`

## Cau hinh
Sua `src/config.h`:
- `SERVER_ADDRESS`: IP:port hoac cfx.re/join/xxx (mac dinh 180.93.114.220:30120)
- `FIVEM_DOWNLOAD_URL`: link tai FiveM

## Su dung
- Chay `FiveMLauncher.exe`
- Hoac truyen server qua command line: `FiveMLauncher.exe 127.0.0.1:30120`
- Launcher tu tim FiveM.exe o cac duong dan pho bien
- Neu khong thay, mo trang tai FiveM
- Mo FiveM voi `+connect <server>` -> vao thẳng server, khong hien Rockstar login

## Test server
Server test dang chay tai 180.93.114.220:30120 (xem FiveMServer_Test/)
