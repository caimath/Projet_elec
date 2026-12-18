#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "datalogger.h"
#include "session.h"
#include "acquisition.h"
#include "record.h"

static uint8_t memory[EE_SIZE], baseline[EE_SIZE];
static unsigned calls, writes, failAt, corruptAt, busyAt;
static uint32_t now;
static bool acquisitionActive;
static unsigned starts;
static Status sourceStatus = ST_OK;
static Mesure source = {849346200UL, {2345,10132}, {2452,6520}};
static MeteoRecord record;

Status EEPROM_ReadByte(uint16_t address, uint8_t *out)
{
    assert(address < EE_SIZE && out != NULL);
    ++calls;
    if (calls == busyAt) return ST_BUSY;
    if (calls == failAt) return ST_TIMEOUT;
    *out = memory[address];
    if (calls == corruptAt) *out ^= 1u;
    return ST_OK;
}
Status EEPROM_WriteByte(uint16_t address, uint8_t byte)
{
    assert(address < EE_SIZE);
    ++calls;
    if (calls == busyAt) return ST_BUSY;
    if (calls == failAt) return ST_TIMEOUT;
    ++writes; memory[address] = byte;
    return ST_OK;
}
Status Acquisition_Request(void)
{
    if (acquisitionActive) return ST_BUSY;
    acquisitionActive = true; ++starts;
    return ST_OK;
}
Status Acquisition_GetResult(Mesure *out)
{
    assert(acquisitionActive && out != NULL);
    if (sourceStatus == ST_BUSY) return ST_BUSY;
    acquisitionActive = false;
    if (sourceStatus == ST_OK) *out = source;
    return sourceStatus;
}
static uint32_t millis(void) { return now; }
static const DL_Backend backend = {EE_SIZE, EEPROM_ReadByte, EEPROM_WriteByte};
static const DL_Backend smallBackend = {64, EEPROM_ReadByte, EEPROM_WriteByte};

static void reset(void)
{
    calls = writes = failAt = corruptAt = busyAt = starts = 0;
    acquisitionActive = false; sourceStatus = ST_OK;
    DL_Init();
    assert(DL_InitWithBackend(&backend) == ST_OK);
    Session_Init(millis);
    assert(calls == 0 && DL_GetClearResult() == ST_EMPTY);
}
static void update(void)
{
    unsigned before = calls;
    DL_Update();
    assert(calls - before <= 1u);
}
static Status finish(void)
{
    for (unsigned i = 0; i < 3000u && DL_GetStatus() == ST_BUSY; ++i) update();
    assert(DL_GetStatus() != ST_BUSY);
    return DL_GetStatus();
}
static uint16_t count(void)
{
    DL_Metadata m;
    assert(DL_GetMetadata(&m) == ST_OK);
    return m.count;
}
static void mount(void)
{
    assert(DL_RequestMount() == ST_OK);
    Status s = finish();
    assert(s == ST_OK || s == ST_EMPTY);
}
static void append(void)
{
    assert(DL_RequestRecord() == ST_OK);
    assert(finish() == ST_OK && DL_GetRecord(&record) == ST_OK);
}
static void clear(void)
{
    assert(DL_RequestClear() == ST_OK && finish() == ST_EMPTY);
    assert(DL_GetClearResult() == ST_OK && count() == 0u);
}

static void testJournal(void)
{
    memset(memory, 0xFF, sizeof memory); reset(); mount();
    assert(count() == 0 && DL_GetCapacity() == 120);
    assert(DL_GetRecord(NULL) == ST_INVALID && DL_GetMetadata(NULL) == ST_INVALID);
    assert(DL_SetInterval(5) == ST_OK);
    append();
    assert(record.temperature == 24 && record.humidite == 65 && record.pression == 163);
    assert(count() == 1 && Record_PressureHpa(&record) == 1013);
    source.sht.temperature = -525; append(); source.sht.temperature = 2452;
    assert(record.temperature == -5 && count() == 2);
    reset();
    assert(DL_RequestReadIndex(0) == ST_OK && finish() == ST_OK);
    assert(DL_GetRecord(&record) == ST_OK && record.temperature == 24 && count() == 2);
    assert(DL_RequestReadIndex(1) == ST_OK && finish() == ST_OK);
    assert(DL_GetRecord(&record) == ST_OK && record.temperature == -5);
    assert(DL_RequestReadIndex(2) == ST_OK && finish() == ST_INVALID);
    sourceStatus = ST_TIMEOUT; append(); sourceStatus = ST_OK;
    assert(record.erreur == ST_TIMEOUT && record.temperature == 0 && count() == 3);
    assert(DL_SetInterval(8) == ST_INVALID);
    clear();
    assert(calls > 1028u);
    for (unsigned i = 0; i < EE_SIZE; ++i) assert(memory[i] == 0xFFu);
    assert(DL_RequestRead() == ST_OK && finish() == ST_EMPTY);
    append(); assert(count() == 1);
    reset(); assert(DL_InitWithBackend(&smallBackend) == ST_OK);
    assert(DL_GetCapacity() == 8);
}

static void testCutsAndFailures(void)
{
    memset(memory, 0xFF, sizeof memory); reset(); mount(); append();
    memcpy(baseline, memory, sizeof memory);
    for (unsigned cut = 0; cut <= 42u; ++cut) {
        memcpy(memory, baseline, sizeof memory); reset(); mount();
        calls = 0; source.sht.temperature = 3000;
        assert(DL_RequestRecord() == ST_OK);
        for (unsigned n = 0; calls < cut && n < 100u; ++n) update();
        assert(calls == cut);
        reset(); mount();
        assert(count() == (cut >= 41u ? 2u : 1u));
        assert(DL_RequestReadIndex(0) == ST_OK && finish() == ST_OK);
        assert(DL_GetRecord(&record) == ST_OK && record.temperature == 24);
        if (count() == 2u) {
            assert(DL_RequestReadIndex(1) == ST_OK && finish() == ST_OK);
            assert(DL_GetRecord(&record) == ST_OK && record.temperature == 30);
        }
    }
    source.sht.temperature = 2452;
    for (unsigned failure = 1; failure <= 42u; ++failure) {
        memcpy(memory, baseline, sizeof memory); reset(); mount();
        calls = 0; failAt = failure;
        assert(DL_RequestRecord() == ST_OK && finish() == ST_TIMEOUT);
        assert(calls == failure);
        update(); assert(calls == failure);
        reset(); mount();
        assert(count() == (failure == 42u ? 2u : 1u));
    }
    /* Les erreurs de verification arretent avant de publier le nouveau count. */
    memcpy(memory, baseline, sizeof memory); reset(); mount();
    calls = 0; corruptAt = 2;
    assert(DL_RequestRecord() == ST_OK && finish() == ST_IO);
    reset(); mount(); assert(count() == 1);
    calls = 0; busyAt = 1; append(); assert(count() == 2 && calls == 43u);
    memcpy(baseline, memory, sizeof memory);
    /* Dernier entete corrompu : revenir au precedent, jamais lire un record partiel. */
    memory[16 + 12] ^= 1u; reset(); mount(); assert(count() == 1);
    memory[12] ^= 1u; reset();
    assert(DL_RequestMount() == ST_OK && finish() == ST_CORRUPT);
}

static void testClear(void)
{
    memcpy(memory, baseline, sizeof memory); reset(); mount();
    assert(count() == 2);
    assert(DL_RequestClear() == ST_OK);
    assert(DL_RequestClear() == ST_BUSY && DL_RequestRecord() == ST_BUSY && DL_RequestRead() == ST_BUSY);
    calls = 0; assert(finish() == ST_EMPTY && calls == 1028u);
    for (unsigned cut = 0; cut <= 1028u; ++cut) {
        memcpy(memory, baseline, sizeof memory); reset();
        assert(DL_RequestClear() == ST_OK);
        for (unsigned n = 0; n < cut; ++n) update();
        reset(); mount();
        assert(count() == (cut < 3u ? 2u : 0u));
    }
    for (unsigned failure = 1; failure <= 1028u; ++failure) {
        memset(memory, 0x36, sizeof memory); reset();
        failAt = failure;
        assert(DL_RequestClear() == ST_OK && finish() == ST_TIMEOUT);
        assert(calls == failure && DL_GetClearResult() == ST_TIMEOUT);
        update(); assert(calls == failure);
        if ((failure % 2u) == 0u) {
            memset(memory, 0x36, sizeof memory); reset(); corruptAt = failure;
            assert(DL_RequestClear() == ST_OK && finish() == ST_IO);
            assert(calls == failure && DL_GetClearResult() == ST_IO);
        }
    }
    memset(memory, 0xFF, sizeof memory); memory[0]='D'; memory[1]='L'; reset();
    assert(DL_RequestRecord() == ST_OK && finish() == ST_INVALID && writes == 0u);
    clear(); append();
}

static void testCapacity(void)
{
    memset(memory, 0xFF, sizeof memory); reset(); mount();
    for (unsigned n = 0; n < DL_GetCapacity(); ++n) { append(); assert(count() == n + 1u); }
    unsigned before = calls;
    assert(DL_RequestRecord() == ST_FULL && calls == before);
    reset(); mount(); assert(count() == 120u);
    assert(DL_RequestReadIndex(119) == ST_OK && finish() == ST_OK);
}

static void finishPending(void)
{
    for (unsigned i = 0; i < 500u && Session_GetState() != DL_IDLE && DL_GetStatus() == ST_BUSY; ++i) {
        update(); Session_Update();
    }
}

static void testSession(void)
{
    DL_Config config = {2,3};
    memset(memory, 0xFF, sizeof memory); reset(); mount(); now = UINT32_MAX - 1000u;
    assert(Session_Start(&config) == ST_OK);
    Session_Update();
    assert(Session_GetCompleted() == 0u && DL_GetStatus() == ST_BUSY);
    finishPending(); assert(Session_GetCompleted() == 1 && count() == 1);
    now += 1999; Session_Update(); assert(starts == 1);
    now += 1; Session_Update(); assert(starts == 2);
    Session_Stop(); assert(Session_GetState() == DL_STOPPING);
    finishPending(); assert(Session_GetState() == DL_IDLE && count() == 2);
    assert(Session_Start(&config) == ST_INVALID);
    clear(); assert(Session_Start(&config) == ST_OK);
    for (unsigned n = 0; n < 3u; ++n) {
        now += 2000; Session_Update(); finishPending();
        assert(Session_GetCompleted() == n + 1u);
    }
    assert(Session_GetState() == DL_IDLE && Session_GetResult() == ST_OK && count() == 3u);
    clear();
    assert(Session_Start(&config) == ST_OK); Session_Update();
    assert(DL_RequestClear() == ST_OK); Session_Update();
    assert(Session_GetState() == DL_IDLE && finish() == ST_EMPTY);
}

static void testReset(void)
{
    /* Une coupure restaure soit le journal precedent, soit le journal vide.
     * La purge ne doit jamais modifier les octets des mesures. */
    for (unsigned cut = 0; cut <= 36u; ++cut) {
        memcpy(memory, baseline, sizeof memory); reset(); mount();
        calls = 0;
        assert(DL_RequestReset() == ST_OK && DL_RequestReset() == ST_BUSY);
        assert(DL_RequestRecord() == ST_BUSY && DL_RequestClear() == ST_BUSY);
        for (unsigned n = 0; n < cut; ++n) update();
        assert(calls == cut && memcmp(memory + HEADER_SIZE, baseline + HEADER_SIZE, EE_SIZE - HEADER_SIZE) == 0);
        reset(); mount();
        assert(count() == (cut < 33u ? 2u : 0u));
    }
    for (unsigned failure = 1; failure <= 36u; ++failure) {
        memcpy(memory, baseline, sizeof memory); reset(); mount();
        calls = 0; failAt = failure;
        assert(DL_RequestReset() == ST_OK && finish() == ST_TIMEOUT);
        assert(calls == failure && DL_GetResetResult() == ST_TIMEOUT);
        update(); assert(calls == failure);
        reset(); mount(); assert(count() == (failure <= 33u ? 2u : 0u));
        if ((failure % 2u) == 0u) {
            memcpy(memory, baseline, sizeof memory); reset(); mount();
            calls = 0; corruptAt = failure;
            assert(DL_RequestReset() == ST_OK && finish() == ST_IO && DL_GetResetResult() == ST_IO);
        }
    }
    memcpy(memory, baseline, sizeof memory); reset(); mount();
    calls = writes = 0; busyAt = 1;
    assert(DL_RequestReset() == ST_OK && finish() == ST_EMPTY);
    assert(DL_GetResetResult() == ST_OK && calls == 37u && writes == 18u && count() == 0u);
    assert(DL_RequestReadIndex(0) == ST_OK && finish() == ST_EMPTY);
    /* Apres la purge, une corruption du nouvel entete ne doit pas faire
     * reapparaitre l'ancien journal. */
    memory[12] ^= 1u; reset();
    assert(DL_RequestMount() == ST_OK && finish() == ST_CORRUPT);
    memset(memory, 0xFF, sizeof memory); reset(); mount();
    for (unsigned n = 0; n < 300u; ++n) {
        append(); assert(count() == 1u);
        assert(DL_RequestReset() == ST_OK && finish() == ST_EMPTY);
        reset(); mount(); assert(count() == 0u);
    }
}

static void testAutomatic(void)
{
    DL_Config config = {DL_DEFAULT_INTERVAL_S,DL_CAPACITY};
    memset(memory, 0xFF, sizeof memory); reset(); mount(); now = 1234u;
    assert(Session_StartAuto(&config, 0) == ST_INVALID);
    assert(Session_StartAuto(&config, DL_CYCLE_MAX_S + 1u) == ST_INVALID);
    assert(Session_StartAuto(&config, DL_DEFAULT_CYCLE_S) == ST_OK);
    /* Une mesure immediate, puis 119 autres : journal plein a 119 minutes.
     * Le reset attend l'echeance de deux heures, sans acquisition en trop. */
    for (unsigned n = 0; n < 120u; ++n) {
        now = 1234u + n * 60000UL; Session_Update(); finishPending();
        assert(count() == n + 1u && Session_GetState() == DL_WAIT);
    }
    now = 1234u + 7199999UL; Session_Update();
    assert(count() == 120u && starts == 120u && DL_GetStatus() != ST_BUSY);
    now += 1u; Session_Update();
    assert(Session_GetState() == DL_CLEARING && starts == 120u);
    finishPending(); assert(count() == 1u && starts == 121u && Session_GetState() == DL_WAIT);
    now += 7200000UL; Session_Update(); finishPending();
    assert(count() == 1u && starts == 122u);
    Session_Stop(); now += 7200000UL; Session_Update();
    assert(Session_GetState() == DL_IDLE && count() == 1u && starts == 122u);

    /* Reprise compatible apres OFF ; un changement de cadence ne peut pas
     * reinterpreter les mesures qui sont encore dans le journal. */
    config.intervalle_s = 2;
    assert(Session_StartAuto(&config, 60) == ST_INVALID && count() == 1u);
    config.intervalle_s = 60;
    assert(Session_StartAuto(&config, 60) == ST_OK);
    Session_Update(); assert(starts == 122u); Session_Stop();

    /* Capacite injectee plus petite : recycler avant une neuvieme mesure. */
    memset(memory, 0xFF, sizeof memory); reset();
    assert(DL_InitWithBackend(&smallBackend) == ST_OK); mount();
    config.intervalle_s = 2; config.nombreMesures = DL_GetCapacity(); now = 0;
    assert(Session_StartAuto(&config, 100) == ST_OK);
    for (unsigned n = 0; n < 8u; ++n) {
        now = n * 2000UL; Session_Update(); finishPending(); assert(count() == n + 1u);
    }
    now += 2000u; Session_Update(); finishPending();
    assert(count() == 1u && starts == 9u);
    /* Stop pendant la purge : terminer la purge, sans nouvelle acquisition. */
    now += 100000UL; Session_Update(); assert(Session_GetState() == DL_CLEARING);
    Session_Stop(); finishPending();
    assert(Session_GetState() == DL_IDLE && count() == 0u && starts == 9u);

    /* Une echeance ne doit pas interrompre l'acquisition engagee. */
    memset(memory, 0xFF, sizeof memory); reset(); mount();
    config.nombreMesures = 120; now = 0; sourceStatus = ST_BUSY;
    assert(Session_StartAuto(&config, 1) == ST_OK); Session_Update(); update();
    now = 1000u; Session_Update(); assert(Session_GetState() == DL_ACQUIRE && calls == 32u);
    sourceStatus = ST_OK;
    while (Session_GetState() != DL_CLEARING) { update(); Session_Update(); }
    assert(count() == 1u && starts == 1u);
    finishPending(); assert(count() == 1u && starts == 2u);

    /* Une verification de purge en erreur suspend tout redemarrage. */
    now += 1000u; Session_Update(); failAt = calls + 36u; finishPending();
    assert(Session_GetState() == DL_ERROR && Session_GetResult() == ST_TIMEOUT && starts == 2u);
    unsigned before = calls;
    now += 100000u; Session_Update(); update();
    assert(calls == before && starts == 2u);

    /* Horloge monotone qui deborde pendant le cycle. */
    memset(memory, 0xFF, sizeof memory); reset(); mount(); now = UINT32_MAX - 500u;
    assert(Session_StartAuto(&config, 1) == ST_OK); Session_Update(); finishPending();
    now += 999u; Session_Update(); assert(starts == 1u);
    now += 1u; Session_Update(); finishPending(); assert(starts == 2u && count() == 1u);
    /* Le Clear manuel annule aussi la repetition automatique. */
    assert(DL_RequestClear() == ST_OK); Session_Update();
    assert(Session_GetState() == DL_IDLE && finish() == ST_EMPTY);
    now += 100000u; Session_Update(); assert(starts == 2u);
}

int main(void)
{
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
    testJournal(); testCutsAndFailures(); testClear(); testCapacity(); testSession();
    testReset(); testAutomatic();
    puts("OK: journal, commits, coupures, pannes, Clear, purge logique et cycles automatiques.");
    return 0;
}

