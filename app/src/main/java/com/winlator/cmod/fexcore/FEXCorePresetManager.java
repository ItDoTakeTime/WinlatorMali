package com.winlator.cmod.fexcore;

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

public class FEXCorePresetManager {
    public static EnvVars getEnvVars(Context context, String id) {
        if (id == null) return new EnvVars();
        EnvVars envVars = new EnvVars();

        if (id.equals(FEXCorePreset.STABILITY)) {
            envVars.put("FEX_TSOENABLED", "1");
            envVars.put("FEX_VECTORTSOENABLED", "1");
            envVars.put("FEX_MEMCPYSETTSOENABLED", "1");
            envVars.put("FEX_HALFBARRIERTSOENABLED", "1");
            envVars.put("FEX_X87REDUCEDPRECISION", "0");
            envVars.put("FEX_MULTIBLOCK", "0");
        }
        else if (id.equals(FEXCorePreset.COMPATIBILITY)) {
            envVars.put("FEX_TSOENABLED", "1");
            envVars.put("FEX_VECTORTSOENABLED", "1");
            envVars.put("FEX_MEMCPYSETTSOENABLED", "1");
            envVars.put("FEX_HALFBARRIERTSOENABLED", "1");
            envVars.put("FEX_X87REDUCEDPRECISION", "0");
            envVars.put("FEX_MULTIBLOCK", "1");
        }
        else if (id.equals(FEXCorePreset.INTERMEDIATE)) {
            envVars.put("FEX_TSOENABLED", "1");
            envVars.put("FEX_VECTORTSOENABLED", "0");
            envVars.put("FEX_MEMCPYSETTSOENABLED", "0");
            envVars.put("FEX_HALFBARRIERTSOENABLED", "1");
            envVars.put("FEX_X87REDUCEDPRECISION", "0");
            envVars.put("FEX_MULTIBLOCK", "1");
        }
        else if (id.equals(FEXCorePreset.PERFORMANCE)) {
            envVars.put("FEX_TSOENABLED", "0");
            envVars.put("FEX_VECTORTSOENABLED", "0");
            envVars.put("FEX_MEMCPYSETTSOENABLED", "0");
            envVars.put("FEX_HALFBARRIERTSOENABLED", "0");
            envVars.put("FEX_X87REDUCEDPRECISION", "1");
            envVars.put("FEX_MULTIBLOCK", "1");
        }
        else if (id.equals(FEXCorePreset.PERFORMANCE_X87_OFF)) {
            envVars.put("FEX_TSOENABLED", "0");
            envVars.put("FEX_VECTORTSOENABLED", "0");
            envVars.put("FEX_MEMCPYSETTSOENABLED", "0");
            envVars.put("FEX_HALFBARRIERTSOENABLED", "0");
            envVars.put("FEX_X87REDUCEDPRECISION", "0");
            envVars.put("FEX_MULTIBLOCK", "1");
        }
        else if (id.equals(FEXCorePreset.PERFORMANCE_TSO)) {
            envVars.put("FEX_TSOENABLED", "1");
            envVars.put("FEX_VECTORTSOENABLED", "0");
            envVars.put("FEX_MEMCPYSETTSOENABLED", "0");
            envVars.put("FEX_HALFBARRIERTSOENABLED", "0");
            envVars.put("FEX_X87REDUCEDPRECISION", "1");
            envVars.put("FEX_MULTIBLOCK", "1");
        }
        else if (id.equals(FEXCorePreset.UNREAL_ENGINE_3)) {
            envVars.put("FEX_TSOENABLED", "1");
            envVars.put("FEX_VECTORTSOENABLED", "1");
            envVars.put("FEX_MEMCPYSETTSOENABLED", "1");
            envVars.put("FEX_HALFBARRIERTSOENABLED", "1");
            envVars.put("FEX_X87REDUCEDPRECISION", "1");
            envVars.put("FEX_MULTIBLOCK", "0");
        }
        else if (id.equals(FEXCorePreset.DENUVO)) {
            envVars.put("FEX_TSOENABLED", "0");
            envVars.put("FEX_VECTORTSOENABLED", "0");
            envVars.put("FEX_MEMCPYSETTSOENABLED", "0");
            envVars.put("FEX_HALFBARRIERTSOENABLED", "0");
            envVars.put("FEX_X87REDUCEDPRECISION", "1");
            envVars.put("FEX_MULTIBLOCK", "1");
            envVars.put("FEX_SMC_CHECKS", "full");
            envVars.put("FEX_HIDEHYPERVISORBIT", "1");
        }
        else if (id.startsWith(FEXCorePreset.CUSTOM)) {
            for (String[] preset : customPresetsIterator(context)) {
                if (preset[0].equals(id)) {
                    if (preset.length > 2) envVars.putAll(preset[2]);
                    break;
                }
            }
        }

        return envVars;
    }

    public static ArrayList<FEXCorePreset> getPresets(Context context) {
        ArrayList<FEXCorePreset> presets = new ArrayList<>();
        presets.add(new FEXCorePreset(FEXCorePreset.STABILITY, context.getString(R.string.stability)));
        presets.add(new FEXCorePreset(FEXCorePreset.COMPATIBILITY, context.getString(R.string.compatibility)));
        presets.add(new FEXCorePreset(FEXCorePreset.INTERMEDIATE, context.getString(R.string.intermediate)));
        presets.add(new FEXCorePreset(FEXCorePreset.PERFORMANCE, context.getString(R.string.performance)));
        presets.add(new FEXCorePreset(FEXCorePreset.PERFORMANCE_X87_OFF, context.getString(R.string.performance_x87_off)));
        presets.add(new FEXCorePreset(FEXCorePreset.PERFORMANCE_TSO, context.getString(R.string.performance_tso)));
        presets.add(new FEXCorePreset(FEXCorePreset.UNREAL_ENGINE_3, context.getString(R.string.unreal_engine_3)));
        presets.add(new FEXCorePreset(FEXCorePreset.DENUVO, context.getString(R.string.denuvo)));
        for (String[] preset : customPresetsIterator(context)) presets.add(new FEXCorePreset(preset[0], preset[1]));
        return presets;
    }

    public static FEXCorePreset getPreset(Context context, String id) {
        for (FEXCorePreset preset : getPresets(context)) if (preset.id.equals(id)) return preset;
        return null;
    }

    private static Iterable<String[]> customPresetsIterator(Context context) {
        SharedPreferences preferences = PreferenceManager.getDefaultSharedPreferences(context);
        String stored = preferences.getString("fexcore_custom_presets", "");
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

    public static int getNextPresetId(Context context) {
        int maxId = 0;
        for (String[] preset : customPresetsIterator(context)) {
            try {
                String id = preset[0].toUpperCase(Locale.ENGLISH);
                if (id.startsWith(FEXCorePreset.CUSTOM + "-")) {
                    maxId = Math.max(maxId, Integer.parseInt(id.replace(FEXCorePreset.CUSTOM + "-", "")));
                }
            } catch (Exception e) {}
        }
        return maxId+1;
    }

    public static void editPreset(Context context, String id, String name, EnvVars envVars) {
        String key = "fexcore_custom_presets";
        SharedPreferences preferences = PreferenceManager.getDefaultSharedPreferences(context);
        StringBuilder stored = new StringBuilder();
        String safeName = sanitizePresetField(name);
        String safeEnvVars = sanitizePresetField(envVars != null ? envVars.toString() : "");
        for (String[] preset : customPresetsIterator(context)) {
            if (id != null && preset[0].equals(id)) preset = new String[]{id, safeName, safeEnvVars};
            if (stored.length() > 0) stored.append(',');
            stored.append(preset[0]).append('|').append(preset[1]).append('|').append(preset[2]);
        }
        if (id == null) {
            if (stored.length() > 0) stored.append(',');
            stored.append(FEXCorePreset.CUSTOM).append('-').append(getNextPresetId(context))
                    .append('|').append(safeName).append('|').append(safeEnvVars);
        }
        preferences.edit().putString(key, stored.toString()).apply();
    }

    private static String sanitizePresetField(String value) {
        if (value == null) return "";
        return value.replace("|", "").replace(",", "")
                .replace("\\r", "").replace("\\n", "");
    }

    public static void duplicatePreset(Context context, String id) {
        ArrayList<FEXCorePreset> presets = getPresets(context);
        FEXCorePreset originPreset = null;
        for (FEXCorePreset preset : presets) {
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
            for (FEXCorePreset preset : presets) {
                if (preset.name.equals(newName)) {
                    found = true;
                    break;
                }
            }
            if (!found) break;
        }

        editPreset(context, null, newName, getEnvVars(context, originPreset.id));
    }

    public static void removePreset(Context context, String id) {
        String key = "fexcore_custom_presets";
        SharedPreferences preferences = PreferenceManager.getDefaultSharedPreferences(context);
        StringBuilder stored = new StringBuilder();
        for (String[] preset : customPresetsIterator(context)) {
            if (preset[0].equals(id)) continue;
            if (stored.length() > 0) stored.append(',');
            stored.append(preset[0]).append('|').append(preset[1]).append('|').append(preset[2]);
        }
        preferences.edit().putString(key, stored.toString()).apply();
    }

    public static void exportPreset(Context context, String id) {
        File presetFile = null;
        SharedPreferences preferences = PreferenceManager.getDefaultSharedPreferences(context);
        for (String[] preset : customPresetsIterator(context)) {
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
            presetFile = new File(directory, "fexcore_" + fileName + ".wbp");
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

    public static void importPreset(Context context, InputStream stream) {
        if (context == null || stream == null) return;
        String key = "fexcore_custom_presets";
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
        stored.append(FEXCorePreset.CUSTOM).append('-').append(getNextPresetId(context))
                .append('|').append(safeName).append('|').append(safeEnvVars);
        preferences.edit().putString(key, stored.toString()).apply();
    }

    public static void loadSpinner(Spinner spinner, String selectedId) {
        Context context = spinner.getContext();
        ArrayList<FEXCorePreset> presets = getPresets(context);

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
            return ((FEXCorePreset)adapter.getItem(selectedPosition)).id;
        }
        else return FEXCorePreset.COMPATIBILITY;
    }
}
