#include "session.h"
#include "datalogger.h"
#include "config.h"
#include <stddef.h>

static uint32_t (*nowMs)(void);
static DL_Config settings;
static DL_State state;
static Status result;
static uint32_t lastStart;
static uint16_t completed;
static bool first, pending, stopRequested;

void Session_Init(uint32_t (*millis)(void))
{
    nowMs = millis; state = DL_IDLE; result = ST_EMPTY;
    completed = 0; pending = stopRequested = false;
}

Status Session_Start(const DL_Config *config)
{
    DL_Metadata metadata;
    Status status;
    if (state == DL_WAIT || state == DL_ACQUIRE || state == DL_STOPPING) return ST_BUSY;
    if (config == NULL || nowMs == NULL || config->intervalle_s < DL_INTERVAL_MIN_S ||
        config->intervalle_s > DL_INTERVAL_MAX_S || config->nombreMesures == 0u ||
        config->nombreMesures > DL_GetCapacity()) return ST_INVALID;
    status = DL_GetMetadata(&metadata);
    if (status != ST_OK) return status;
    /* Une nouvelle session requiert un journal vide : pas d'ecrasement implicite. */
    if (metadata.count != 0u) return ST_INVALID;
    status = DL_SetInterval(config->intervalle_s);
    if (status != ST_OK) return status;
    settings = *config; completed = 0; first = true;
    pending = stopRequested = false; result = ST_BUSY; state = DL_WAIT;
    return ST_OK;
}

void Session_Stop(void)
{
    if (state != DL_WAIT && state != DL_ACQUIRE && state != DL_STOPPING) return;
    stopRequested = true;
    if (pending) state = DL_STOPPING;
    else { state = DL_IDLE; result = ST_OK; }
}

void Session_Update(void)
{
    DL_Metadata metadata = {0,0,0};
    Status status;
    uint32_t now;
    if (state != DL_WAIT && state != DL_ACQUIRE && state != DL_STOPPING) return;
    if (DL_GetClearResult() == ST_BUSY) {
        pending = false; stopRequested = true; state = DL_IDLE; result = ST_OK;
        return;
    }
    if (pending) {
        status = DL_GetStatus();
        if (status == ST_BUSY) return;
        pending = false;
        if (status == ST_OK) status = DL_GetMetadata(&metadata);
        if (status != ST_OK) {
            state = DL_ERROR; result = status; return;
        }
        completed = metadata.count;
        if (stopRequested || completed >= settings.nombreMesures) {
            state = DL_IDLE; result = ST_OK; return;
        }
        state = DL_WAIT;
    }
    if (stopRequested) { state = DL_IDLE; result = ST_OK; return; }
    now = nowMs();
    /* Soustraction non signee : le debordement du compteur ms est accepte. */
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
