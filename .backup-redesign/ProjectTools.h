#pragma once
#include "Model.h"

// Project integrity and portability: media references, relinking, collecting media, archives,
// backups and autosave. Everything here works on a Song and files, so it can be tested without the UI.

namespace ProjectTools
{
    /** Every audio file the song refers to, once each. */
    inline std::vector<juce::String> mediaFiles (const Song& s)
    {
        std::vector<juce::String> out;
        for (auto& t : s.tracks)
            for (auto& r : t.regions)
                if (r.isAudio() && std::find (out.begin(), out.end(), r.file) == out.end()) out.push_back (r.file);
        return out;
    }

    inline std::vector<juce::String> missingMedia (const Song& s)
    {
        std::vector<juce::String> out;
        for (auto& f : mediaFiles (s)) if (! juce::File (f).existsAsFile()) out.push_back (f);
        return out;
    }

    /** Looks for the missing files by name under the given folders (and their sub-folders) and points the regions at what it finds.
        Only an unambiguous match is used: if two files have the same name the file is left alone. Returns how many files were relinked. */
    inline int relinkMissing (Song& s, const std::vector<juce::File>& roots, int maxEntries = 300000)
    {
        const auto missing = missingMedia (s);
        if (missing.empty()) return 0;
        std::map<juce::String, std::vector<juce::String>> byName;
        for (auto& m : missing) byName[juce::File (m).getFileName()];
        int seen = 0;
        for (auto& root : roots)
        {
            if (! root.isDirectory()) continue;
            for (auto it : juce::RangedDirectoryIterator (root, true, "*", juce::File::findFiles))
            {
                if (++seen > maxEntries) break;
                auto found = byName.find (it.getFile().getFileName());
                if (found != byName.end() && std::find (found->second.begin(), found->second.end(), it.getFile().getFullPathName()) == found->second.end())
                    found->second.push_back (it.getFile().getFullPathName());
            }
        }
        std::map<juce::String, juce::String> remap;
        for (auto& m : missing)
        {
            auto& c = byName[juce::File (m).getFileName()];
            if (c.size() == 1) remap[m] = c[0];
        }
        for (auto& t : s.tracks) for (auto& r : t.regions) if (r.isAudio()) { auto f = remap.find (r.file); if (f != remap.end()) r.file = f->second; }
        return (int) remap.size();
    }

    /** What collecting media into a folder would do: files to copy, and where each ends up. */
    inline std::vector<std::pair<juce::File, juce::File>> collectPlan (const Song& s, const juce::File& destDir)
    {
        std::vector<std::pair<juce::File, juce::File>> plan;
        std::set<juce::String> used;
        for (auto& f : mediaFiles (s))
        {
            juce::File src (f);
            if (! src.existsAsFile()) continue;
            if (src.isAChildOf (destDir)) continue;                    // already collected
            auto dest = destDir.getChildFile (src.getFileName());
            for (int n = 2; used.count (dest.getFullPathName()) || (dest.existsAsFile() && dest.getSize() != src.getSize()); ++n)
                dest = destDir.getChildFile (src.getFileNameWithoutExtension() + " " + juce::String (n) + src.getFileExtension());
            used.insert (dest.getFullPathName());
            plan.push_back ({ src, dest });
        }
        return plan;
    }

    inline void applyRemap (Song& s, const std::vector<std::pair<juce::File, juce::File>>& plan)
    {
        std::map<juce::String, juce::String> m;
        for (auto& p : plan) m[p.first.getFullPathName()] = p.second.getFullPathName();
        for (auto& t : s.tracks) for (auto& r : t.regions) if (r.isAudio()) { auto f = m.find (r.file); if (f != m.end()) r.file = f->second; }
    }

    /** Copies the files of a plan; returns how many were copied. progress gets 0..1 and returns false to stop. */
    inline int copyPlan (const std::vector<std::pair<juce::File, juce::File>>& plan, const std::function<bool (double)>& progress = nullptr)
    {
        int n = 0;
        for (size_t i = 0; i < plan.size(); ++i)
        {
            if (progress && ! progress ((double) i / (double) std::max<size_t> (1, plan.size()))) break;
            plan[i].second.getParentDirectory().createDirectory();
            if (plan[i].second.existsAsFile() || plan[i].first.copyFileTo (plan[i].second)) ++n;
        }
        return n;
    }

    /** Writes a self-contained archive: the project and a copy of every audio file, with relative references, in one zip. */
    inline bool writeArchive (const Song& song, const juce::String& name, const juce::File& zipFile, const std::function<bool (double)>& progress = nullptr)
    {
        auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("overdub-archive-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
        tmp.createDirectory();
        Song copy = song;
        const auto audioDir = tmp.getChildFile (name + " Audio");
        auto plan = collectPlan (copy, audioDir);
        const bool copied = copyPlan (plan, progress) == (int) plan.size();
        applyRemap (copy, plan);
        auto proj = tmp.getChildFile (name + ".overdub");
        bool ok = copied && proj.replaceWithText (juce::JSON::toString (copy.toVar (tmp)));
        if (ok)
        {
            juce::ZipFile::Builder builder;
            builder.addFile (proj, 5, name + "/" + proj.getFileName());
            for (auto& f : audioDir.findChildFiles (juce::File::findFiles, false)) builder.addFile (f, 0, name + "/" + audioDir.getFileName() + "/" + f.getFileName());
            zipFile.deleteFile();
            juce::FileOutputStream os (zipFile);
            ok = os.openedOk() && builder.writeToStream (os, nullptr);
        }
        tmp.deleteRecursively();
        return ok;
    }

    // ---------- backups (one folder beside the project, newest first) ----------
    inline juce::File backupFolder (const juce::File& project) { return project.getSiblingFile (project.getFileNameWithoutExtension() + " Backups"); }

    inline juce::File makeBackup (const juce::File& project, int keep = 20)
    {
        if (! project.existsAsFile() || project.getSize() == 0) return {};
        auto dir = backupFolder (project);
        dir.createDirectory();
        auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S");
        auto dest = dir.getChildFile (project.getFileNameWithoutExtension() + " " + stamp + ".overdub");
        for (int n = 2; dest.existsAsFile(); ++n) dest = dir.getChildFile (project.getFileNameWithoutExtension() + " " + stamp + " " + juce::String (n) + ".overdub");
        if (! project.copyFileTo (dest)) return {};
        auto all = dir.findChildFiles (juce::File::findFiles, false, "*.overdub");
        std::sort (all.begin(), all.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
        for (int i = keep; i < all.size(); ++i) all.getReference (i).deleteFile();
        return dest;
    }

    inline std::vector<juce::File> listBackups (const juce::File& project)
    {
        std::vector<juce::File> out;
        auto all = backupFolder (project).findChildFiles (juce::File::findFiles, false, "*.overdub");
        std::sort (all.begin(), all.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
        for (auto& f : all) out.push_back (f);
        return out;
    }

    // ---------- autosave and crash recovery ----------
    inline juce::File autosaveDir (const juce::File& dataDir) { return dataDir.getChildFile ("Autosave"); }
    inline juce::String autosaveKey (const juce::File& project) { return project == juce::File() ? juce::String ("untitled") : juce::String::toHexString (project.getFullPathName().hashCode64()); }

    /** Writes the current state beside, not over, the saved project. Media paths stay absolute so the file can be opened from anywhere. */
    inline bool writeAutosave (const juce::File& dataDir, const Song& song, const juce::File& project)
    {
        auto dir = autosaveDir (dataDir);
        dir.createDirectory();
        auto* root = new juce::DynamicObject();
        root->setProperty ("project", project.getFullPathName());
        root->setProperty ("savedAt", juce::Time::getCurrentTime().toISO8601 (true));
        root->setProperty ("song", song.toVar());                 // no base folder: absolute media paths
        return dir.getChildFile (autosaveKey (project) + ".json").replaceWithText (juce::JSON::toString (juce::var (root)));
    }

    inline void clearAutosave (const juce::File& dataDir, const juce::File& project) { autosaveDir (dataDir).getChildFile (autosaveKey (project) + ".json").deleteFile(); }

    struct Autosave { juce::File file, project; juce::String savedAt; };
    inline std::vector<Autosave> listAutosaves (const juce::File& dataDir)
    {
        std::vector<Autosave> out;
        for (auto& f : autosaveDir (dataDir).findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            auto v = juce::JSON::parse (f);
            if (v["song"].isObject()) out.push_back ({ f, juce::File (v["project"].toString()), v["savedAt"].toString() });
        }
        return out;
    }
}
