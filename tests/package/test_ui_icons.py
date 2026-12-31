#!/usr/bin/env python3
"""Host-side contract checks for the icon-theme boot menu (UiIcons.c).

Compiles the production renderer unchanged with UNIXNU_ICON_HOST against the
checked-in icon and font data.  No firmware or theme files are needed.
"""
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
LIB = ROOT / "package/UniXNUPkg/Library/UniXNULib"

PROBE = r"""
#include "UiIcons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 1680u
#define H 2520u
#define PIX(x, y) Pixels[(y) * W + (x)]

static int failures;
#define CHECK(cond) do { if (!(cond)) { \
  printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static UINT32 non_black(const UINT32 *Pixels, UINT32 X0, UINT32 Y0, UINT32 X1, UINT32 Y1)
{
  UINT32 Count = 0;
  for (UINT32 Y = Y0; Y < Y1; Y++) {
    for (UINT32 X = X0; X < X1; X++) {
      if (PIX(X, Y) != 0) {
        Count++;
      }
    }
  }
  return Count;
}

static void describe(const char *Title, UINT32 Kind, UINT32 Action, const char *Args, ICON_ENTRY_INFO *Info)
{
  memset(Info, 0, sizeof(*Info));
  IconUiDescribeEntry(Info, Kind, Action, Title, Args);
}

int main(void)
{
  static const struct { const char *Title; UINT32 Kind; UINT32 Action; UINT32 Icon; UINT32 Flags; const char *Badge; } Cases[] = {
    { "macOS", IconEntryXnu, IconActionNone, IconAssetApple, 0, NULL },
    { "macOS 27.3", IconEntryXnu, IconActionNone, IconAssetApple, 0, NULL },
    { "macOS (recovery)", IconEntryXnu, IconActionNone, IconAssetApple, 0, NULL },
    { "macOS Safe Mode", IconEntryXnu, IconActionNone, IconAssetApple, ICON_ENTRY_BADGE, "SAFE" },
    { "Windows 11", IconEntryXnu, IconActionNone, IconAssetWindows, 0, NULL },
    { "Android", IconEntryLinux, IconActionNone, IconAssetAndroid, 0, NULL },
    { "Linux 6.12", IconEntryLinux, IconActionNone, IconAssetLinux, 0, NULL },
    { "EFI Shell", IconEntryEfi, IconActionNone, IconAssetHardDrive, 0, NULL },
    { "Boot Shell", IconEntryAction, IconActionNone, IconAssetTool, ICON_ENTRY_ACTION, NULL },
    { "Restart", IconEntryAction, IconActionReset, IconAssetRestart, ICON_ENTRY_ACTION, NULL },
    { "Power off", IconEntryAction, IconActionShutdown, IconAssetShutdown, ICON_ENTRY_ACTION, NULL },
    { "Exit", IconEntryAction, IconActionExit, IconAssetBootloader, ICON_ENTRY_ACTION, NULL },
    { "Tools", IconEntryAction, IconActionTools, IconAssetToolSmall, ICON_ENTRY_ACTION, NULL },
  };
  ICON_ENTRY_INFO Info;

  for (size_t I = 0; I < sizeof(Cases) / sizeof(Cases[0]); I++) {
    describe(Cases[I].Title, Cases[I].Kind, Cases[I].Action, NULL, &Info);
    CHECK(strcmp(Info.Label, Cases[I].Title) == 0);
    if (Info.Icon != Cases[I].Icon || Info.Flags != Cases[I].Flags) {
      printf("case %zu %s: icon %d (want %d) flags %u (want %u)\n", I, Cases[I].Title,
             (int)Info.Icon, (int)Cases[I].Icon, Info.Flags, Cases[I].Flags);
      failures++;
    }
    CHECK(Info.Icon == Cases[I].Icon);
    CHECK(Info.Flags == Cases[I].Flags);
    CHECK((Info.Badge == NULL) == (Cases[I].Badge == NULL));
    if (Info.Badge != NULL) {
      CHECK(strcmp(Info.Badge, Cases[I].Badge) == 0);
    }
  }

  describe("macOS", IconEntryXnu, IconActionNone, "-x -v", &Info);
  CHECK(Info.Flags == ICON_ENTRY_BADGE);
  describe("macOS", IconEntryXnu, IconActionNone, "-x86 no", &Info);
  CHECK(Info.Flags == 0);
  describe("macOS", IconEntryXnu, IconActionNone, "-v", &Info);
  CHECK((Info.Flags & ICON_ENTRY_BADGE) == 0);
  /* Action row wins over a title that looks like an OS name. */
  describe("Windows", IconEntryXnu, IconActionReset, NULL, &Info);
  CHECK(Info.Icon == IconAssetRestart);
  /* Resetting into Android is the board's way of booting Android: system icon. */
  describe("Restart to Android (ABL_normal)", IconEntryAction, IconActionReset, NULL, &Info);
  CHECK(Info.Icon == IconAssetAndroid);
  CHECK(Info.Flags == 0);
  CHECK(strcmp(Info.Label, "Android") == 0);

  {
    char Buf[128];
    strcpy(Buf, "OPPO Pad Mini (OPD2515) - macOS 27.3 (Stable)");
    IconUiTrimDevicePrefix(Buf);
    CHECK(strcmp(Buf, "macOS 27.3 (Stable)") == 0);
    strcpy(Buf, "Booting OPPO Pad Mini (OPD2515) - macOS 27.3 (Stable) in 3 s");
    IconUiTrimDevicePrefix(Buf);
    CHECK(strcmp(Buf, "Booting macOS 27.3 (Stable) in 3 s") == 0);
    strcpy(Buf, "Android");
    IconUiTrimDevicePrefix(Buf);
    CHECK(strcmp(Buf, "Android") == 0);
    strcpy(Buf, "macOS 27.3");
    IconUiTrimDevicePrefix(Buf);
    CHECK(strcmp(Buf, "macOS 27.3") == 0);
  }

  UINT32 *Pixels = calloc((size_t)W * H, sizeof(UINT32));
  CHECK(Pixels != NULL);
  if (Pixels == NULL) {
    return 1;
  }

  ICON_ENTRY_INFO Infos[3];
  describe("macOS", IconEntryXnu, IconActionNone, NULL, &Infos[0]);
  describe("macOS Safe Mode", IconEntryXnu, IconActionNone, NULL, &Infos[1]);
  describe("Android", IconEntryLinux, IconActionNone, NULL, &Infos[2]);

  ICON_UI Ui;
  IconUiInit(&Ui, Pixels, W, H);
  IconUiLayout(&Ui, Infos, 3);
  CHECK(Ui.MainCount == 3);
  CHECK(Ui.MainLeft >= 0);
  CHECK(Ui.MainLeft + 2 * Ui.MainPitch + Ui.IconSize <= W);
  CHECK(Ui.LabelTop > Ui.MainTop);
  CHECK(Ui.CursorTop > Ui.LabelTop);

  ICON_FRAME_INFO Frame = { "0.5.5", NULL, FALSE };
  IconUiFrame(&Ui, &Frame);
  CHECK(non_black(Pixels, 0, 0, W, 64) == 0);
  /* Version string is appended with a 'v' and drawn bottom-right. */
  CHECK(non_black(Pixels, W - 400, H - 200, W, H) > 0);
  /* The whole frame area is cleared: nothing left of a previous frame. */
  UINT32 X, Y, Wd, Ht;
  IconUiGetDirty(&Ui, &X, &Y, &Wd, &Ht);
  /* The first frame clears every pixel. */
  CHECK(Wd == W && Ht == H);

  for (UINT32 I = 0; I < 3; I++) {
    UINT32 Cx = Ui.MainLeft + I * Ui.MainPitch + Ui.MainPitch / 2;
    UINT32 X0 = Cx > Ui.MainSlotHalf ? Cx - Ui.MainSlotHalf : 0;
    UINT32 X1 = Cx + Ui.MainSlotHalf;
    if (X1 > W) {
      X1 = W;
    }

    UINT32 Before = non_black(Pixels, X0, Ui.MainTop, X1, Ui.MainTop + Ui.IconSize);
    IconUiDrawEntry(&Ui, Infos, 3, I, I == 0);
    CHECK(non_black(Pixels, X0, Ui.MainTop, X1, Ui.MainTop + Ui.IconSize) > Before);
    CHECK(non_black(Pixels, X0, Ui.LabelTop, X1, Ui.LabelTop + 120) > 0);
  }

  /* Only the selected entry carries the selector arrow under its label. */
  CHECK(non_black(Pixels, Ui.MainLeft, Ui.CursorTop, Ui.MainLeft + Ui.CursorSize, Ui.CursorTop + Ui.CursorSize) > 0);
  UINT32 Slot1 = Ui.MainLeft + Ui.MainPitch;
  CHECK(non_black(Pixels, Slot1, Ui.CursorTop, Slot1 + Ui.CursorSize, Ui.CursorTop + Ui.CursorSize) == 0);

  /* The SAFE badge is drawn above the icon tile's right corner. */
  UINT32 BadgeCx = Ui.MainLeft + Ui.MainPitch + Ui.MainPitch / 2;
  CHECK(non_black(Pixels, BadgeCx - 60, Ui.MainTop - 40, BadgeCx + 120, Ui.MainTop + 60) > 0);

  IconUiDrawStatus(&Ui, 0, "Booting macOS in 3 s", FALSE);
  CHECK(non_black(Pixels, 0, Ui.StatusTop[0] - 4, W, Ui.StatusTop[0] + 44) > 0);
  IconUiDrawStatus(&Ui, 1, "Up/Down: select    Enter: boot    1-9: boot entry    Esc: stop timer", FALSE);
  CHECK(non_black(Pixels, 0, Ui.StatusTop[1] - 4, W, Ui.StatusTop[1] + 36) > 0);
  IconUiGetDirty(&Ui, &X, &Y, &Wd, &Ht);
  CHECK(Wd > 0 && Ht > 0);
  CHECK(X + Wd <= W && Y + Ht <= H);

  /* Ten main entries shrink to fit without overlapping or leaving the screen. */
  ICON_ENTRY_INFO Many[10];
  for (UINT32 I = 0; I < 10; I++) {
    describe("macOS 27.3 (Stable)", IconEntryXnu, IconActionNone, NULL, &Many[I]);
  }

  IconUiInit(&Ui, Pixels, W, H);
  IconUiLayout(&Ui, Many, 10);
  CHECK(Ui.MainLeft >= 0);
  CHECK(Ui.MainLeft + 9 * Ui.MainPitch + Ui.IconSize <= W);
  CHECK(Ui.MainPitch >= Ui.IconSize);

  free(Pixels);
  if (failures != 0) {
    return 1;
  }
  printf("ok\n");
  return 0;
}
"""


class UiIconsTest(unittest.TestCase):
    def test_host_probe(self):
        sources = [LIB / "UiIcons.c", LIB / "UiIconsData.c", LIB / "FontInter.c"]
        with tempfile.TemporaryDirectory() as tmp:
            probe = Path(tmp) / "probe.c"
            exe = Path(tmp) / "probe"
            probe.write_text(PROBE)
            subprocess.run(
                [
                    "clang", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-DUNIXNU_ICON_HOST", f"-I{LIB}",
                    str(probe), *(str(s) for s in sources), "-o", str(exe),
                ],
                check=True,
            )
            result = subprocess.run([str(exe)], check=False, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("ok", result.stdout)


if __name__ == "__main__":
    unittest.main()
