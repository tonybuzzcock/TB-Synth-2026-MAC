// preset_test.cpp
// Checks the preset file: save, reload in a fresh store (another instance or a
// later session), merging slots, folder creation, and damaged files.

#include "Presets.h"
#include "FactoryPresets.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unistd.h>

using namespace tbsyn;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (! ok) ++failures;
}

int main()
{
    char tmpl[] = "/tmp/tbsynth_presets_XXXXXX";
    const char* dir = mkdtemp (tmpl);
    if (! dir) { std::printf ("mkdtemp failed\n"); return 1; }
    const std::string file = std::string (dir) + "/nested/folders/Presets.txt";

    std::printf ("Presets\n");
    PresetStore a;
    a.setPath (file);
    check (! a.load(), "missing file reads as factory presets only");
    {
        bool emptyOk = true, factoryOk = true;
        for (int s = 0; s < kNumPresetSlots; ++s)
        {
            bool isFactory = false;
            for (int f = 0; f < kNumFactoryPresets; ++f)
                if (bankSlot (kFactoryPresets[f].instrument, kFactoryPresets[f].key) == s) isFactory = true;
            if (! isFactory && a.has (s)) emptyOk = false;
            if (isFactory && ! a.has (s)) factoryOk = false;
        }
        check (emptyOk, "every other key starts empty");
        check (factoryOk, "the factory presets are there");
        float w[kNumParams];
        const int wurli = bankSlot (kWurlitzer, 0), clav = bankSlot (kClavinet, 0), clav2 = bankSlot (kClavinet, 1), sol = bankSlot (kSolina, 0);
        check (a.name (wurli) == "Supertramp" && a.name (clav) == "Superstition" && a.name (clav2) == "Quatro" && a.name (sol) == "Moroder"
               && a.name (bankSlot (kOBX, 0)) == "Queen" && a.name (bankSlot (kOBX, 1)) == "Japan" && a.name (bankSlot (kOBX, 2)) == "Foxx"
               && a.name (bankSlot (kMinimoog, 0)) == "Carlos",
               "factory presets: Supertramp, Superstition, Quatro, Moroder, Queen, Japan, Foxx, Carlos");
        check (a.name (bankSlot (kWurlitzer, 1)) == "Shine My Machine" && a.get (bankSlot (kWurlitzer, 1), w)
               && std::fabs (w[kWuDrive] - 0.48f) < 1e-6f && w[kWuVib] == 0.0f, "factory preset: Shine My Machine");
        check (a.get (wurli, w) && instIndex (w[kInst]) == kWurlitzer && std::fabs (w[kWuVol] - 0.85f) < 1e-6f
               && w[kWuVib] == 0.0f && w[kMgCutoff] == kParams[kMgCutoff].def,
               "a factory preset selects its instrument, sets what it lists and leaves the rest at defaults");
    }

    const int A = bankSlot (kCembalet, 0);      // a bank with no factory presets
    float v1[kNumParams], v2[kNumParams];
    for (int i = 0; i < kNumParams; ++i) { v1[i] = (float) i / kNumParams; v2[i] = 1.0f - v1[i]; }
    a.put (A + 2, v1);
    check (a.save(), "saves, creating the folders");

    PresetStore b;
    b.setPath (file);
    check (b.load() && b.has (A + 2) && ! b.has (A), "a fresh store sees the saved slot");
    float got[kNumParams];
    bool same = b.get (A + 2, got);
    for (int i = 0; i < kNumParams; ++i) if (std::fabs (got[i] - v1[i]) > 1e-5f) same = false;
    check (same, "every value round-trips");

    // Another instance adds a slot; the first one reloads before saving its own
    b.put (A + 7, v2); b.save();
    a.load(); a.put (A, v2); a.save();
    PresetStore c; c.setPath (file); c.load();
    check (c.has (A) && c.has (A + 2) && c.has (A + 7), "slots from different instances are kept");

    // Names: saved, reloaded, kept when the slot's settings are saved again,
    // cleaned (one line, trimmed, 40 characters at most)
    c.setName (A + 2, "  Big slow flange\nwith POS  ");
    c.setName (A + 7, "Slapback");
    c.save();
    PresetStore n; n.setPath (file); n.load();
    check (n.name (A + 2) == "Big slow flange with POS" && n.name (A + 7) == "Slapback" && n.name (A).empty(),
           "names round-trip, cleaned to one line");
    n.put (A + 2, v2); n.save();
    PresetStore n2; n2.setPath (file); n2.load();
    check (n2.name (A + 2) == "Big slow flange with POS", "re-saving a slot keeps its name");
    n2.setName (A + 7, std::string (60, 'x'));
    check (n2.name (A + 7).size() == (size_t) kMaxPresetName, "long names cut to 40 characters");
    n2.setName (A + 7, "");
    n2.save();
    PresetStore n3; n3.setPath (file); n3.load();
    check (n3.has (A + 7) && n3.name (A + 7).empty(), "a name can be cleared");

    // Damaged lines are skipped, out-of-range values clamped, short lines padded
    FILE* f = std::fopen (file.c_str(), "a");
    std::fprintf (f, "slot 99: 0.5 0.5\nslot %d: rubbish\nslot %d: 7.0 -3.0 0.25\n", A + 5, A + 4);
    std::fclose (f);
    PresetStore d; d.setPath (file); d.load();
    float s4[kNumParams];
    const bool okDamaged = d.has (A + 2) && ! d.has (A + 4) && d.get (A + 3, s4)
                        && s4[0] == 1.0f && s4[1] == 0.0f && std::fabs (s4[2] - 0.25f) < 1e-6f
                        && s4[kNumParams - 1] == kParams[kNumParams - 1].def;
    check (okDamaged, "damaged lines ignored, values clamped, missing values defaulted");

    // A file that is not ours is ignored rather than misread
    f = std::fopen (file.c_str(), "w"); std::fprintf (f, "hello\nslot 1: 0.1\n"); std::fclose (f);
    PresetStore e; e.setPath (file);
    check (! e.load() && ! e.has (A) && e.has (bankSlot (kWurlitzer, 0)), "foreign file ignored (factory presets only)");

    // A first-release file (8 shared slots) moves into the instruments' banks
    {
        f = std::fopen (file.c_str(), "w");
        std::fprintf (f, "TBSYNTH-PRESETS 1\n");
        const float instHammond = stepValue (kHammond, 7), instWurli = stepValue (kWurlitzer, 7);   // the first release: 7 instruments
        std::fprintf (f, "slot 1: %.6f 0.5\nname 1: Gospel organ\n", instHammond);
        std::fprintf (f, "slot 2: %.6f 0.6\nname 2: My Wurli\n", instWurli);
        std::fprintf (f, "slot 5: %.6f 0.7\n", instHammond);
        std::fclose (f);
        PresetStore m; m.setPath (file);
        check (m.load(), "a first-release file is read");
        check (m.has (bankSlot (kHammond, 2)) && m.name (bankSlot (kHammond, 2)) == "Gospel organ" && m.has (bankSlot (kHammond, 3)),
               "its B-3 presets go to the B-3 bank, in order");
        check (m.name (bankSlot (kWurlitzer, 0)) == "Supertramp" && m.name (bankSlot (kWurlitzer, 1)) == "Shine My Machine"
               && m.name (bankSlot (kWurlitzer, 2)) == "My Wurli",
               "factory presets keep the first keys; earlier saves follow them");
        check (m.name (0) == "Carlos" && ! m.has (14), "nothing of theirs is left in the Minimoog bank");
    }

    // Factory keys are locked: always their preset, never saved over or renamed
    {
        PresetStore z; z.setPath (file); z.load();
        const int fk = bankSlot (kOBX, 0);
        float w[kNumParams];
        for (int i = 0; i < kNumParams; ++i) w[i] = 0.5f;
        z.put (fk, w);
        z.setName (fk, "Mine");
        check (z.name (fk) == "Queen" && z.get (fk, w) && w[kOxO2Saw] == 1.0f, "a factory key can't be saved over or renamed");
        check (PresetStore::isFactory (fk) && ! PresetStore::isFactory (bankSlot (kOBX, 13)), "factory keys are known");
        // a user preset found on a factory key (an older file) moves to the next free key
        f = std::fopen (file.c_str(), "w");
        const int oldFk = kOBX * 8 + 1;      // the OB-X's first key in a banks-of-8 file
        std::fprintf (f, "TBSYNTH-PRESETS 3\nslot %d: %.6f 0.3\nname %d: My OB pad\n", oldFk, stepValue (kOBX, 8), oldFk);
        std::fclose (f);
        PresetStore y; y.setPath (file); y.load();
        check (y.name (fk) == "Queen" && y.name (bankSlot (kOBX, 13)) == "My OB pad",
               "a user preset on a factory key moves after the factory presets (the OB-X ones, then it)");
        y.save();
        PresetStore x; x.setPath (file); x.load();
        check (x.name (bankSlot (kOBX, 13)) == "My OB pad" && x.name (fk) == "Queen" && ! x.has (bankSlot (kOBX, 14)),
               "and stays there (saved factory presets aren't moved again)");
    }

    // A file from before the Multiman: its INSTRUMENT values (k / 6) are converted
    {
        f = std::fopen (file.c_str(), "w");
        const int oldClav = kClavinet * 8 + 4 + 1;   // banks of 8, seven instruments
        std::fprintf (f, "TBSYNTH-PRESETS 2\nslot %d: %.6f\nname %d: Old clav\n", oldClav, 1.0f, oldClav);
        std::fclose (f);
        PresetStore q; q.setPath (file); q.load();
        float w[kNumParams];
        check (q.get (bankSlot (kClavinet, 4), w) && instIndex (w[kInst]) == kClavinet,
               "a Clavinet preset saved before the Multiman still selects the Clavinet");
    }

    // A banks-of-8 file (before the preset menus): key k becomes entry k of the menu
    {
        f = std::fopen (file.c_str(), "w");
        const int oldWurli3 = kWurlitzer * 8 + 2 + 1;
        std::fprintf (f, "TBSYNTH-PRESETS 3\nslot %d: %.6f\nname %d: Wurli 3\n", oldWurli3, stepValue (kWurlitzer, 8), oldWurli3);
        std::fclose (f);
        PresetStore q; q.setPath (file); q.load();
        check (q.name (bankSlot (kWurlitzer, 2)) == "Wurli 3" && q.name (bankSlot (kWurlitzer, 0)) == "Supertramp",
               "presets from the 8-key banks keep their places in the menus");
    }

    // A file from the 8-instrument build (menus of 99, INSTRUMENT as k / 7)
    {
        f = std::fopen (file.c_str(), "w");
        std::fprintf (f, "TBSYNTH-PRESETS 4\nslot %d: %.6f\nname %d: Multi strings\n", bankSlot (kMultiman, 0) + 1, 1.0f, bankSlot (kMultiman, 0) + 1);
        std::fclose (f);
        PresetStore q; q.setPath (file); q.load();
        float w[kNumParams];
        check (q.get (bankSlot (kMultiman, 0), w) && instIndex (w[kInst]) == kMultiman, "a Multiman preset from the 8-instrument build still selects the Multiman");
    }

    std::printf ("  default location: %s\n", PresetStore::defaultPath().c_str());
    std::string cmd = std::string ("rm -rf '") + dir + "'";
    if (std::system (cmd.c_str()) != 0) std::printf ("  (could not remove %s)\n", dir);

    {
        // deleting: a user preset goes; a factory preset is hidden, stays hidden after a reload, and can be restored
        const std::string f2 = std::string (dir) + "/delete/Presets.txt";
        PresetStore d;
        d.setPath (f2);
        d.load();
        float v[kNumParams];
        for (int i = 0; i < kNumParams; ++i) v[i] = kParams[i].def;
        v[kInst] = instValue (kSolina);
        const int mine = bankSlot (kSolina, 20), fac = bankSlot (kSolina, 0);
        d.put (mine, v); d.setName (mine, "Mine");
        d.remove (mine); d.remove (fac);
        check (d.save(), "saved after deleting");
        PresetStore e2;
        e2.setPath (f2);
        e2.load();
        check (! e2.has (mine) && ! e2.has (fac) && e2.anyHidden (kSolina) && e2.has (bankSlot (kSolina, 1)),
               "a deleted user preset is gone; a deleted factory preset stays hidden; the rest are kept");
        check (! e2.anyHidden (kOBX), "only that instrument's bank is affected");
        check (e2.restoreFactory (kSolina) && e2.has (fac) && e2.name (fac) == "Moroder" && ! e2.anyHidden (kSolina), "restoring brings the factory preset back");
        check (! e2.restoreFactory (kSolina), "restoring again does nothing");
    }
    std::printf ("\n%s (%d failure%s)\n", failures ? "FAILED" : "ALL PRESET CHECKS PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
