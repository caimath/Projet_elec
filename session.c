#include "session.h"
#include "datalogger.h"
#include "config.h"
#include <stddef.h>

static uint32_t (*nowMs)(void);
static DL_Config settings;
static DL_State state;
static Status result;
static uint32_t lastStart, cycleStart, cycleMs;
static uint16_t completed;
static bool first, pending, stopRequested, automatic, recycling;

static bool active(void)
{
    return state == DL_WAIT || state == DL_ACQUIRE || state == DL_STOPPING || state == DL_CLEARING;
}

static void fail(Status status)
{
    automatic = false; state = DL_ERROR; result = status;
}

void Session_Init(uint32_t (*millis)(void))
{
    nowMs = millis; state = DL_IDLE; result = ST_EMPTY;
    completed = 0; first = pending = stopRequested = automatic = recycling = false;
}

static Status start(const DL_Config *config, uint32_t cycle_s)
{
    DL_Metadata metadata;
    Status status;
    if (active() || DL_GetStatus() == ST_BUSY) return ST_BUSY;
    if (config == NULL || nowMs == NULL || config->intervalle_s < DL_INTERVAL_MIN_S ||
        config->intervalle_s > DL_INTERVAL_MAX_S || config->nombreMesures == 0u ||
        config->nombreMesures > DL_GetCapacity()) return ST_INVALID;
    status = DL_GetMetadata(&metadata);
    if (status != ST_OK) return status;
    /* Le mode ponctuel conserve son contrat. En automatique, reprendre le
     * journal sans changer la cadence deja inscrite dans son entete. */
    if (metadata.count != 0u) {
        if (cycle_s == 0u || metadata.interval_s != config->intervalle_s) return ST_INVALID;
    } else {
        status = DL_SetInterval(config->intervalle_s);
        if (status != ST_OK) return status;
    }
    settings = *config; completed = metadata.count; first = completed == 0u;
    lastStart = cycleStart = nowMs(); cycleMs = cycle_s * 1000UL;
    automatic = cycle_s != 0u; recycling = false;
    pending = stopRequested = false; result = ST_BUSY; state = DL_WAIT;
    return ST_OK;
}

Status Session_Start(const DL_Config *config) { return start(config, 0); }

Status Session_StartAuto(const DL_Config *config, uint32_t cycle_s)
{
    if (cycle_s < DL_CYCLE_MIN_S || cycle_s > DL_CYCLE_MAX_S) return ST_INVALID;
    return start(config, cycle_s);
}

void Session_Stop(void)
{
    if (!active()) return;
    stopRequested = true; automatic = false;
    if (pending || recycling) state = DL_STOPPING;
    else { state = DL_IDLE; result = ST_OK; }
}

void Session_Update(void)
{
    DL_Metadata metadata = {0,0,0};
    Status status;
    uint32_t now;
    if (!active()) return;
    if (DL_GetClearResult() == ST_BUSY) {
        pending = automatic = recycling = false; stopRequested = true;
        state = DL_IDLE; result = ST_OK;
        return;
    }
    if (recycling) {
        status = DL_GetResetResult();
        if (status == ST_BUSY) return;
        recycling = false;
        if (status != ST_OK) { fail(status); return; }
        status = DL_GetMetadata(&metadata);
        if (status != ST_OK) { fail(status); return; }
        if (metadata.count != 0u) { fail(ST_CORRUPT); return; }
        completed = 0;
        if (stopRequested) { state = DL_IDLE; result = ST_OK; return; }
        status = DL_SetInterval(settings.intervalle_s);
        if (status != ST_OK) { fail(status); return; }
        cycleStart = nowMs(); first = true; state = DL_WAIT;
    }
    if (pending) {
        status = DL_GetStatus();
        if (status == ST_BUSY) return;
        pending = false;
        if (status == ST_OK) status = DL_GetMetadata(&metadata);
        if (status != ST_OK) {
            fail(status); return;
        }
        completed = metadata.count;
        if (stopRequested || (!automatic && completed >= settings.nombreMesures)) {
            state = DL_IDLE; result = ST_OK; return;
        }
        state = DL_WAIT;
    }
    if (stopRequested) { state = DL_IDLE; result = ST_OK; return; }
    now = nowMs();
    /* Soustraction non signee : le debordement du compteur ms est accepte. */
    if (automatic && ((uint32_t)(now - cycleStart) >= cycleMs ||
        (completed >= settings.nombreMesures && (uint32_t)(now - lastStart) >= settings.intervalle_s * 1000UL))) {
        /* Aucun reset tant qu'un append est en cours ; la prochaine mesure
         * attend le commit vide et la verification de l'ancien entete. */
        status = DL_RequestReset();
        if (status == ST_BUSY) return;
        if (status != ST_OK) { fail(status); return; }
        recycling = true; state = DL_CLEARING;
        return;
    }
    if (!first && (uint32_t)(now - lastStart) < settings.intervalle_s * 1000UL) return;
    status = DL_RequestRecord();
    if (status == ST_BUSY) return;
    if (status != ST_OK) { result = status; state = status == ST_FULL ? DL_FULL : DL_ERROR; return; }
    first = false; pending = true; lastStart = now; state = DL_ACQUIRE;
}

DL_State Session_GetState(void) { return state; }
Status Session_GetResult(void) { return result; }
uint16_t Session_GetCompleted(void) { return completed; }
uint16_t Session_GetTarget(void) { return settings.nombreMesures; }
