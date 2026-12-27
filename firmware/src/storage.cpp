#include "storage.h"
#include "config.h"

#include <Preferences.h>
#include <cmath>

namespace {
constexpr char KEY_SCHEMA[]     = "schema";
constexpr char KEY_TARGET_ML[]  = "target_ml";
constexpr char KEY_TODAY_ML[]   = "today_ml";
constexpr char KEY_TOTAL_ML[]   = "total_ml";
constexpr char KEY_FLOW_RATE[]  = "flow_rate";
constexpr char KEY_NIGHT_LED[]  = "night_led";
constexpr char KEY_MUTED[]      = "muted";
constexpr char KEY_BAT_CAL[]    = "bat_cal";
} // namespace

PumpSettings StorageManager::makeDefaults() {
    PumpSettings cfg{};
    cfg.targetMl         = WATER_DEFAULT_ML;
    cfg.todayMl          = 0;
    cfg.totalMl          = 0;
    cfg.flowRateMlPerSec = FLOW_RATE_DEFAULT_ML_S;
    cfg.nightLedEnabled  = true;
    cfg.muted            = false;
    cfg.batCalFactor     = BAT_CAL_DEFAULT;
    return cfg;
}

void StorageManager::sanitize(PumpSettings& cfg) {
    if (cfg.targetMl < WATER_MIN_ML || cfg.targetMl > WATER_MAX_ML) {
        cfg.targetMl = WATER_DEFAULT_ML;
    }
    if (!std::isfinite(cfg.flowRateMlPerSec) ||
        cfg.flowRateMlPerSec < FLOW_RATE_MIN_ML_S ||
        cfg.flowRateMlPerSec > FLOW_RATE_MAX_ML_S) {
        cfg.flowRateMlPerSec = FLOW_RATE_DEFAULT_ML_S;
    }
    if (!std::isfinite(cfg.batCalFactor) ||
        cfg.batCalFactor < BAT_CAL_MIN ||
        cfg.batCalFactor > BAT_CAL_MAX) {
        cfg.batCalFactor = BAT_CAL_DEFAULT;
    }
    if (cfg.todayMl > 500000UL) {
        cfg.todayMl = 0;
    }
    if (cfg.totalMl < cfg.todayMl) {
        cfg.totalMl = cfg.todayMl;
    }
}

bool StorageManager::begin() {
    _current   = makeDefaults();
    _persisted = _current;
    _dirty     = false;

    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        // 首次上电命名空间尚不存在，以读写模式创建一次默认配置
        _initialized = true;
        _dirty       = true;
        return saveIfDirty();
    }

    const uint32_t schema = prefs.getUInt(KEY_SCHEMA, 0);
    if (schema != NVS_SCHEMA_VERSION) {
        prefs.end();
        _initialized = true;
        _dirty       = true;
        return saveIfDirty();
    }

    _current.targetMl         = prefs.getUShort(KEY_TARGET_ML, WATER_DEFAULT_ML);
    _current.todayMl          = prefs.getUInt(KEY_TODAY_ML, 0);
    _current.totalMl          = prefs.getUInt(KEY_TOTAL_ML, 0);
    _current.flowRateMlPerSec = prefs.getFloat(KEY_FLOW_RATE, FLOW_RATE_DEFAULT_ML_S);
    _current.nightLedEnabled  = prefs.getBool(KEY_NIGHT_LED, true);
    _current.muted            = prefs.getBool(KEY_MUTED, false);
    _current.batCalFactor     = prefs.getFloat(KEY_BAT_CAL, BAT_CAL_DEFAULT);
    prefs.end();

    sanitize(_current);
    _persisted   = _current;
    _initialized = true;
    _dirty       = false;
    return true;
}

void StorageManager::setTargetMl(uint16_t ml) {
    if (ml < WATER_MIN_ML) ml = WATER_MIN_ML;
    if (ml > WATER_MAX_ML) ml = WATER_MAX_ML;
    if (_current.targetMl != ml) {
        _current.targetMl = ml;
        _dirty = true;
    }
}

void StorageManager::addDispensedWater(uint32_t ml) {
    if (ml == 0) {
        return;
    }
    _current.todayMl += ml;
    _current.totalMl += ml;
    _dirty = true;
}

void StorageManager::resetTodayWater() {
    if (_current.todayMl != 0) {
        _current.todayMl = 0;
        _dirty = true;
    }
}

void StorageManager::setFlowRate(float mlPerSec) {
    if (!std::isfinite(mlPerSec)) {
        return;
    }
    if (mlPerSec < FLOW_RATE_MIN_ML_S) mlPerSec = FLOW_RATE_MIN_ML_S;
    if (mlPerSec > FLOW_RATE_MAX_ML_S) mlPerSec = FLOW_RATE_MAX_ML_S;
    if (std::fabs(_current.flowRateMlPerSec - mlPerSec) >= 0.05f) {
        _current.flowRateMlPerSec = mlPerSec;
        _dirty = true;
    }
}

void StorageManager::setNightLedEnabled(bool enabled) {
    if (_current.nightLedEnabled != enabled) {
        _current.nightLedEnabled = enabled;
        _dirty = true;
    }
}

void StorageManager::setMuted(bool muted) {
    if (_current.muted != muted) {
        _current.muted = muted;
        _dirty = true;
    }
}

void StorageManager::setBatCalFactor(float factor) {
    if (!std::isfinite(factor)) {
        return;
    }
    if (factor < BAT_CAL_MIN) factor = BAT_CAL_MIN;
    if (factor > BAT_CAL_MAX) factor = BAT_CAL_MAX;
    if (std::fabs(_current.batCalFactor - factor) >= 0.001f) {
        _current.batCalFactor = factor;
        _dirty = true;
    }
}

void StorageManager::resetFactoryDefaults() {
    _current = makeDefaults();
    _dirty   = true;
}

bool StorageManager::saveIfDirty() {
    if (!_initialized || !_dirty) {
        return true;
    }

    sanitize(_current);

    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return false;
    }

    const bool schemaMismatch = (prefs.getUInt(KEY_SCHEMA, 0) != NVS_SCHEMA_VERSION);
    if (schemaMismatch) {
        prefs.putUInt(KEY_SCHEMA, NVS_SCHEMA_VERSION);
    }

    if (schemaMismatch || _current.targetMl != _persisted.targetMl) {
        prefs.putUShort(KEY_TARGET_ML, _current.targetMl);
    }
    if (schemaMismatch || _current.todayMl != _persisted.todayMl) {
        prefs.putUInt(KEY_TODAY_ML, _current.todayMl);
    }
    if (schemaMismatch || _current.totalMl != _persisted.totalMl) {
        prefs.putUInt(KEY_TOTAL_ML, _current.totalMl);
    }
    if (schemaMismatch || std::fabs(_current.flowRateMlPerSec - _persisted.flowRateMlPerSec) >= 0.01f) {
        prefs.putFloat(KEY_FLOW_RATE, _current.flowRateMlPerSec);
    }
    if (schemaMismatch || _current.nightLedEnabled != _persisted.nightLedEnabled) {
        prefs.putBool(KEY_NIGHT_LED, _current.nightLedEnabled);
    }
    if (schemaMismatch || _current.muted != _persisted.muted) {
        prefs.putBool(KEY_MUTED, _current.muted);
    }
    if (schemaMismatch || std::fabs(_current.batCalFactor - _persisted.batCalFactor) >= 0.0005f) {
        prefs.putFloat(KEY_BAT_CAL, _current.batCalFactor);
    }

    prefs.end();
    _persisted = _current;
    _dirty     = false;
    return true;
}
