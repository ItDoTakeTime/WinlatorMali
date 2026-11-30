package com.winlator.cmod.box64;

import android.content.Context;
import android.content.SharedPreferences;
import android.net.Uri;
import android.widget.ArrayAdapter;
import android.widget.Spinner;
import android.widget.SpinnerAdapter;

import androidx.preference.PreferenceManager;

import com.winlator.cmod.R;
import com.winlator.cmod.SettingsFragment;
import com.winlator.cmod.core.AppUtils;
import com.winlator.cmod.core.EnvVars;
import com.winlator.cmod.core.FileUtils;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.PrintWriter;
import java.util.ArrayList;
import java.util.Locale;

public abstract class Box64PresetManager {
    public static EnvVars getEnvVars(String prefix, Context context, String id) {
        if (id == null) return new EnvVars();
        String ucPrefix = prefix.toUpperCase(Locale.ENGLISH);
        EnvVars envVars = new EnvVars();

        if (id.equals(Box64Preset.STABILITY)) {
            envVars.put(ucPrefix+"_DYNAREC_SAFEFLAGS", "2");
            envVars.put(ucPrefix+"_DYNAREC_FASTNAN", "0");
            envVars.put(ucPrefix+"_DYNAREC_FASTROUND", "0");
            envVars.put(ucPrefix+"_DYNAREC_X87DOUBLE", "1");
            envVars.put(ucPrefix+"_DYNAREC_BIGBLOCK", "0");
            envVars.put(ucPrefix+"_DYNAREC_STRONGMEM", "2");
            envVars.put(ucPrefix+"_DYNAREC_FORWARD", "128");
            envVars.put(ucPrefix+"_DYNAREC_CALLRET", "0");
            envVars.put(ucPrefix+"_DYNAREC_WAIT", "0");
            if (ucPrefix.equals("BOX64")) {
                envVars.put("BOX64_AVX", "0");
                envVars.put("BOX64_UNITYPLAYER", "1");
                envVars.put("BOX64_MMAP32", "0");
            }
        }
        else if (id.equals(Box64Preset.COMPATIBILITY)) {
            envVars.put(ucPrefix+"_DYNAREC_SAFEFLAGS", "2");
            envVars.put(ucPrefix+"_DYNAREC_FASTNAN", "0");
            envVars.put(ucPrefix+"_DYNAREC_FASTROUND", "0");
            envVars.put(ucPrefix+"_DYNAREC_X87DOUBLE", "1");
            envVars.put(ucPrefix+"_DYNAREC_BIGBLOCK", "0");
            envVars.put(ucPrefix+"_DYNAREC_STRONGMEM", "1");
            envVars.put(ucPrefix+"_DYNAREC_FORWARD", "128");
            envVars.put(ucPrefix+"_DYNAREC_CALLRET", "0");
            envVars.put(ucPrefix+"_DYNAREC_WAIT", "1");
            if (ucPrefix.equals("BOX64")) {
                envVars.put("BOX64_AVX", "0");
                envVars.put("BOX64_UNITYPLAYER", "1");
                envVars.put("BOX64_MMAP32", "0");
            }
        }
        else if (id.equals(Box64Preset.INTERMEDIATE)) {
            envVars.put(ucPrefix+"_DYNAREC_SAFEFLAGS", "2");
            envVars.put(ucPrefix+"_DYNAREC_FASTNAN", "1");
            envVars.put(ucPrefix+"_DYNAREC_FASTROUND", "0");
            envVars.put(ucPrefix+"_DYNAREC_X87DOUBLE", "1");
            envVars.put(ucPrefix+"_DYNAREC_BIGBLOCK", "1");
            envVars.put(ucPrefix+"_DYNAREC_STRONGMEM", "0");
            envVars.put(ucPrefix+"_DYNAREC_FORWARD", "128");
            envVars.put(ucPrefix+"_DYNAREC_CALLRET", "1");
            envVars.put(ucPrefix+"_DYNAREC_WAIT", "1");
            if (ucPrefix.equals("BOX64")) {
                envVars.put("BOX64_AVX", "0");
                envVars.put("BOX64_UNITYPLAYER", "0");
                envVars.put("BOX64_MMAP32", "1");
            }
        }
        else if (id.equals(Box64Preset.PERFORMANCE)) {
            envVars.put(ucPrefix+"_DYNAREC_SAFEFLAGS", "1");
            envVars.put(ucPrefix+"_DYNAREC_FASTNAN", "1");
            envVars.put(ucPrefix+"_DYNAREC_FASTROUND", "1");
            envVars.put(ucPrefix+"_DYNAREC_X87DOUBLE", "0");
            envVars.put(ucPrefix+"_DYNAREC_BIGBLOCK", "3");
            envVars.put(ucPrefix+"_DYNAREC_STRONGMEM", "0");
            envVars.put(ucPrefix+"_DYNAREC_FORWARD", "512");
            envVars.put(ucPrefix+"_DYNAREC_CALLRET", "1");
            envVars.put(ucPrefix+"_DYNAREC_WAIT", "1");
            if (ucPrefix.equals("BOX64")) {
                envVars.put("BOX64_AVX", "0");
                envVars.put("BOX64_UNITYPLAYER", "0");
                envVars.put("BOX64_MMAP32", "1");

            }
        }
        else if (id.equals(Box64Preset.UNITY)) {
            envVars.put(ucPrefix+"_DYNAREC_SAFEFLAGS", "1");
            envVars.put(ucPrefix+"_DYNAREC_FASTNAN", "1");
            envVars.put(ucPrefix+"_DYNAREC_FASTROUND", "1");
            envVars.put(ucPrefix+"_DYNAREC_X87DOUBLE", "0");
            envVars.put(ucPrefix+"_DYNAREC_BIGBLOCK", "3");
            envVars.put(ucPrefix+"_DYNAREC_STRONGMEM", "1");
            envVars.put(ucPrefix+"_DYNAREC_FORWARD", "512");
            envVars.put(ucPrefix+"_DYNAREC_CALLRET", "1");
            envVars.put(ucPrefix+"_DYNAREC_WAIT", "0");
            if (ucPrefix.equals("BOX64")) {
                envVars.put("BOX64_AVX", "2");
                envVars.put("BOX64_UNITYPLAYER", "0");
                envVars.put("BOX64_MMAP32", "0");
                envVars.put("BOX64_DYNAREC_NATIVEFLAGS", "0");

            }
        }
        else if (id.equals(Box64Preset.UNITY_MONO_BLEEDING_EDGE)) {
            envVars.put(ucPrefix+"_DYNAREC_SAFEFLAGS", "1");
            envVars.put(ucPrefix+"_DYNAREC_FASTNAN", "1");
            envVars.put(ucPrefix+"_DYNAREC_FASTROUND", "1");
            envVars.put(ucPrefix+"_DYNAREC_X87DOUBLE", "0");
            envVars.put(ucPrefix+"_DYNAREC_BIGBLOCK", "0");
            envVars.put(ucPrefix+"_DYNAREC_STRONGMEM", "1");
            envVars.put(ucPrefix+"_DYNAREC_FORWARD", "512");
            envVars.put(ucPrefix+"_DYNAREC_CALLRET", "1");
            envVars.put(ucPrefix+"_DYNAREC_WAIT", "0");
            if (ucPrefix.equals("BOX64")) {
                envVars.put("BOX64_AVX", "0");
                envVars.put("BOX64_UNITYPLAYER", "0");
                envVars.put("BOX64_MMAP32", "0");
                envVars.put("BOX64_DYNAREC_NATIVEFLAGS", "0");

            }
        }
        else if (id.equals(Box64Preset.DENUVO)) {
            envVars.put(ucPrefix+"_DYNAREC_SAFEFLAGS", "2");
            envVars.put(ucPrefix+"_DYNAREC_FASTNAN", "0");
            envVars.put(ucPrefix+"_DYNAREC_FASTROUND", "0");
            envVars.put(ucPrefix+"_DYNAREC_X87DOUBLE", "1");
            envVars.put(ucPrefix+"_DYNAREC_BIGBLOCK", "0");
            envVars.put(ucPrefix+"_DYNAREC_STRONGMEM", "3");
            envVars.put(ucPrefix+"_DYNAREC_FORWARD", "512");
            envVars.put(ucPrefix+"_DYNAREC_CALLRET", "0");
            envVars.put(ucPrefix+"_DYNAREC_WAIT", "0");
            if (ucPrefix.equals("BOX64")) {
                envVars.put("BOX64_AVX", "0");
                envVars.put("BOX64_UNITYPLAYER", "1");
                envVars.put("BOX64_MMAP32", "0");
                envVars.put("BOX64_DYNAREC_NATIVEFLAGS", "0");

            }
        }
        else if (id.startsWith(Box64Preset.CUSTOM)) {
            for (String[] preset : customPresetsIterator(prefix, context)) {
                if (preset[0].equals(id)) {
                    if (preset.length > 2) envVars.putAll(preset[2]);
                    break;
                }
            }
        }

        return envVars;
    }

    public static ArrayList<Box64Preset> getPresets(String prefix, Context context) {
        ArrayList<Box64Preset> presets = new ArrayList<>();
        presets.add(new Box64Preset(Box64Preset.STABILITY, context.getString(R.string.stability)));
        presets.add(new Box64Preset(Box64Preset.COMPATIBILITY, context.getString(R.string.compatibility)));
        presets.add(new Box64Preset(Box64Preset.INTERMEDIATE, context.getString(R.string.intermediate)));
        presets.add(new Box64Preset(Box64Preset.PERFORMANCE, context.getString(R.string.performance)));
        presets.add(new Box64Preset(Box64Preset.UNITY, context.getString(R.string.unity)));
        presets.add(new Box64Preset(Box64Preset.UNITY_MONO_BLEEDING_EDGE, context.getString(R.string.unity_mono_bleeding_edge)));
        presets.add(new Box64Preset(Box64Preset.DENUVO, context.getString(R.string.denuvo)));
        for (String[] preset : customPresetsIterator(prefix, context)) presets.add(new Box64Preset(preset[0], preset[1]));
        return presets;
    }

    public static Box64Preset getPreset(String prefix, Context context, String id) {
        for (Box64Preset preset : getPresets(prefix, context)) if (preset.id.equals(id)) return preset;
        return null;
    }

    private static Iterable<String[]> customPresetsIterator(String prefix, Context context) {
        SharedPreferences preferences = PreferenceManager.getDefaultSharedPreferences(context);
        String stored = preferences.getString(prefix+"_custom_presets", "");
        ArrayList<String[]> presets = new ArrayList<>();
        if (stored == null || stored.isEmpty()) return presets;
        for (String record : stored.split(",", -1)) {
            String[] fields = record.split("\\|", 3);
            if (fields.length != 3 || fields[0].trim().isEmpty() ||
                    fields[1].trim().isEmpty()) continue;
            presets.add(fields);
        }
        return presets;
    }

    public static int getNextPresetId(Context context, String prefix) {
        int maxId = 0;
        for (String[] preset : customPresetsIterator(prefix, context)) {
            try {
                String id = preset[0].toUpperCase(Locale.ENGLISH);
                if (id.startsWith(Box64Preset.CUSTOM + "-")) {
                    maxId = Math.max(maxId, Integer.parseInt(id.replace(Box64Preset.CUSTOM + "-", "")));
                }
            } catch (Exception e) {}
        }
        return maxId+1;
    }

    public static void editPreset(String prefix, Context context, String id, String name, EnvVars envVars) {
        String key = prefix+"_custom_presets";
        SharedPreferences preferences = PreferenceManager.getDefaultSharedPreferences(context);
        StringBuilder stored = new StringBuilder();
        String safeName = sanitizePresetField(name);
        String safeEnvVars = sanitizePresetField(envVars != null ? envVars.toString() : "");
        for (String[] preset : customPresetsIterator(prefix, context)) {
            if (id != null && preset[0].equals(id)) preset = new String[]{id, safeName, safeEnvVars};
            if (stored.length() > 0) stored.append(',');
            stored.append(preset[0]).append('|').append(preset[1]).append('|').append(preset[2]);
        }
        if (id == null) {
            if (stored.length() > 0) stored.append(',');
            stored.append(Box64Preset.CUSTOM).append('-').append(getNextPresetId(context, prefix))
                    .append('|').append(safeName).append('|').append(safeEnvVars);
        }
        preferences.edit().putString(key, stored.toString()).apply();
    }

    private static String sanitizePresetField(String value) {
        if (value == null) return "";
        return value.replace("|", "").replace(",", "")
                .replace("\\r", "").replace("\\n", "");
    }

    public static void duplicatePreset(String prefix, Context context, String id) {
        ArrayList<Box64Preset> presets = getPresets(prefix, context);
        Box64Preset originPreset = null;
        for (Box64Preset preset : presets) {
            if (preset.id.equals(id)) {
                originPreset = preset;
                break;
            }
        }
        if (originPreset == null) return;

        String newName;
        for (int i = 1;;i++) {
            newName = originPreset.name+" ("+i+")";
            boolean found = false;
            for (Box64Preset preset : presets) {
                if (preset.name.equals(newName)) {
                    found = true;
                    break;
                }
            }
            if (!found) break;
        }

        editPreset(prefix, context, null, newName, getEnvVars(prefix, context, originPreset.id));
    }

    public static void removePreset(String prefix, Context context, String id) {
        String key = prefix+"_custom_presets";
        SharedPreferences preferences = PreferenceManager.getDefaultSharedPreferences(context);
        StringBuilder stored = new StringBuilder();
        for (String[] preset : customPresetsIterator(prefix, context)) {
            if (preset[0].equals(id)) continue;
            if (stored.length() > 0) stored.append(',');
            stored.append(preset[0]).append('|').append(preset[1]).append('|').append(preset[2]);
        }
        preferences.edit().putString(key, stored.toString()).apply();
    }

    public static void exportPreset(String prefix, Context context, String id) {
        File presetFile = null;
        SharedPreferences preferences = PreferenceManager.getDefaultSharedPreferences(context);
        for (String[] preset : customPresetsIterator(prefix, context)) {
            if (!preset[0].equals(id)) continue;
            String fileName = preset[1].replace("/", "_").replace("\\", "_").replace("..", "_");
            String uriPath = preferences.getString("winlator_path_uri", null);
            File directory;
            if (uriPath != null) {
                String path = FileUtils.getFilePathFromUri(context, Uri.parse(uriPath));
                directory = new File(path, "Presets");
            } else {
                directory = new File(SettingsFragment.DEFAULT_WINLATOR_PATH, "Presets");
            }
            if (!directory.exists() && !directory.mkdirs()) break;
            presetFile = new File(directory, prefix + "_" + fileName + ".wbp");
            try (FileOutputStream fos = new FileOutputStream(presetFile);
                 PrintWriter pw = new PrintWriter(fos)) {
                pw.write("ID:" + preset[0] + "\n");
                pw.write("Name:" + preset[1] + "\n");
                pw.write("EnvVars:" + preset[2] + "\n");
                pw.flush();
                if (pw.checkError()) presetFile = null;
            } catch (IOException e) {
                presetFile = null;
            }
            break;
        }
        if (presetFile != null && presetFile.exists())
            AppUtils.showToast(context, "Preset " + presetFile.getName() + " exported successfully at " + presetFile.getParentFile().getPath());
        else
            AppUtils.showToast(context, "Failed to export preset");
    }

    public static void importPreset(String prefix, Context context, InputStream stream) {
        if (context == null || stream == null) return;
        String key = prefix+"_custom_presets";
        SharedPreferences preferences = PreferenceManager.getDefaultSharedPreferences(context);
        String name = null;
        String envVarsText = null;
        try {
            BufferedReader reader = new BufferedReader(new InputStreamReader(stream));
            String line;
            while ((line = reader.readLine()) != null) {
                int separator = line.indexOf(':');
                if (separator < 0) continue;
                String field = line.substring(0, separator);
                String value = line.substring(separator + 1);
                if ("Name".equals(field)) name = value;
                else if ("EnvVars".equals(field)) envVarsText = value;
            }
        } catch (IOException e) {
            return;
        }
        if (name == null || envVarsText == null || name.trim().isEmpty()) return;
        String safeName = sanitizePresetField(name);
        if (safeName.isEmpty()) return;
        String safeEnvVars = sanitizePresetField(envVarsText);
        safeEnvVars = new EnvVars(safeEnvVars).toString();
        StringBuilder stored = new StringBuilder();
        String current = preferences.getString(key, "");
        if (current != null && !current.isEmpty()) stored.append(current);
        if (stored.length() > 0) stored.append(',');
        stored.append(Box64Preset.CUSTOM).append('-').append(getNextPresetId(context, prefix))
                .append('|').append(safeName).append('|').append(safeEnvVars);
        preferences.edit().putString(key, stored.toString()).apply();
    }

    public static void loadSpinner(String prefix, Spinner spinner, String selectedId) {
        Context context = spinner.getContext();
        ArrayList<Box64Preset> presets = getPresets(prefix, context);

        int selectedPosition = 0;
        for (int i = 0; i < presets.size(); i++) {
            if (presets.get(i).id.equals(selectedId)) {
                selectedPosition = i;
                break;
            }
        }

        spinner.setAdapter(new ArrayAdapter<>(context, android.R.layout.simple_spinner_dropdown_item, presets));
        spinner.setSelection(selectedPosition);
    }

    public static String getSpinnerSelectedId(Spinner spinner) {
        SpinnerAdapter adapter = spinner.getAdapter();
        int selectedPosition = spinner.getSelectedItemPosition();
        if (adapter != null && adapter.getCount() > 0 && selectedPosition >= 0) {
            return ((Box64Preset)adapter.getItem(selectedPosition)).id;
        }
        else return Box64Preset.COMPATIBILITY;
    }
}
