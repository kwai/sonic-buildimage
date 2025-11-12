
#include "tam_counter.h"

#include <logger.h>
#include <schema.h>
#include <ipaddress.h>

#define MUTEX std::unique_lock<std::mutex> _lock(m_mutex);
#define MUTEX_UNLOCK _lock.unlock();

MODCounter::MODCounter(const std::string& instance_id, Configuration *config):
    m_config(config),
    m_instance_id(instance_id)
{
    SWSS_LOG_ENTER();

    m_counter_db = shared_ptr<DBConnector>(new DBConnector("COUNTERS_DB", 0));
    m_counter_table = unique_ptr<Table>(new Table(m_counter_db.get(), COUNTERS_TAM_DM_TABLE));

    m_entries.reserve(m_entry_size);

    updateConfigChange();
    startModCounterThread();
}

MODCounter::~MODCounter(void)
{
    SWSS_LOG_ENTER();

    endModCounterThread();
}

void MODCounter::addCounter(TamModEntry &entry, TamModData &value)
{
    SWSS_LOG_ENTER();

    MUTEX;

    // check MOD data
    //auto it = m_entries.find(entry);
    //if (it != m_entries.end()) {
    if (m_entries.count(entry) != 0) {
        // Update MOD data
        SWSS_LOG_DEBUG("Update MOD status to ACTIVE.");
        value.status = TamModData::TAM_MOD_ACTIVE;
        value.counter += m_entries[entry].counter;
        value.start_timestamp = m_entries[entry].start_timestamp;
        value.hash = m_entries[entry].hash;
        value.update_db = 1;

    } else {
        // First MOD data
        if (m_entries.size() > m_entry_size) {
            SWSS_LOG_NOTICE("Cache too large...");
            return;
        }

        SWSS_LOG_DEBUG("Init MOD status to ACTIVE.");
        value.status = TamModData::TAM_MOD_ACTIVE;
        value.start_timestamp = value.last_timestamp;
        value.hash = entry.hash_value();

        updateCounterDb(entry, value);
    }

    // Update TAM MOD cache
    m_entries[entry] = value;

}

void MODCounter::startModCounterThread()
{
    SWSS_LOG_ENTER();

    m_run_counter_thread = true;

    m_counter_thread = std::make_shared<std::thread>(&MODCounter::modCounterThreadFunc, this);

    auto InstanceName = m_instance_id.substr(0, 15);

    pthread_setname_np(m_counter_thread->native_handle(), InstanceName.c_str());

    SWSS_LOG_INFO("TAM Counter thread started");
}

void MODCounter::endModCounterThread(void)
{
    SWSS_LOG_ENTER();

    MUTEX;

    if (!m_run_counter_thread)
    {
        return;
    }

    m_run_counter_thread = false;


    if (m_counter_thread != nullptr)
    {
        auto count_thread = std::move(m_counter_thread);

        MUTEX_UNLOCK; // NOTE: explicit unlock before join to not cause deadlock

        SWSS_LOG_INFO("Wait for TAM Counter thread to end");

        count_thread->join();
    }

    SWSS_LOG_INFO("TAM Counter thread ended");
}

void MODCounter::updateConfigChange()
{
    uint32_t timeout = m_config->getAgingTime();
    uint32_t update_time = m_config->getCounterPoll();

    if (timeout != m_timeout)
    {
        m_timeout = timeout;
        SWSS_LOG_INFO("Update config : m_timeout = %d ", m_timeout);
    }

    if (update_time != m_counter_update_time)
    {
        m_counter_update_time = update_time;
        SWSS_LOG_INFO("Update config : m_counter_update_time = %d", m_counter_update_time);
    }
}

void MODCounter::modCounterThreadFunc()
{
    SWSS_LOG_ENTER();

    while (m_run_counter_thread)
    {
        MUTEX;

        auto start = std::chrono::steady_clock::now();

        updateConfigChange();
        updateCounter();

        auto finish = std::chrono::steady_clock::now();

        uint32_t delay = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(finish - start).count());

        uint32_t update_time = m_counter_update_time * 1000; // change seconds to milliseconds
        uint32_t correction = delay % update_time;
        correction = update_time - correction;

        MUTEX_UNLOCK; // explicit unlock

        SWSS_LOG_INFO("End of TAM counter thread %s, took %d ms, poll Interval = %d ms, correction = %d ms", m_instance_id.c_str(), delay, update_time, correction);

        uint32_t etr_in_ms = correction;

        while(m_run_counter_thread && etr_in_ms > 0)
        {
            struct timeval sleep_time;
            sleep_time.tv_sec = 0;
            if(etr_in_ms > 500)
            {
                sleep_time.tv_usec = 500 * 1000;
                etr_in_ms -= 500;
            }
            else
            {
                sleep_time.tv_usec = etr_in_ms * 1000;
                etr_in_ms = 0;
            }
            select(0, NULL, NULL, NULL, &sleep_time);
        }
    }
}

void MODCounter::updateCounterDb(const TamModEntry &entry, TamModData &value)
{
    uint64_t start_timestamp = value.start_timestamp.tv_sec * 1000 + value.start_timestamp.tv_usec / 1000;
    uint64_t last_timestamp = value.last_timestamp.tv_sec * 1000 + value.last_timestamp.tv_usec / 1000;

    SWSS_LOG_DEBUG("MOD data update time: start (%ld), last (%ld).", start_timestamp, last_timestamp);

    // Clear Update Counter DB flags
    value.update_db = 0;
    value.update_db_timestamp = value.last_timestamp;

    vector<FieldValueTuple> fieldValues = {
        {"src_ip"          , IpAddress(entry.saddr).to_string()},
        {"dst_ip"          , IpAddress(entry.daddr).to_string()},
        {"src_port"        , to_string(entry.sport)},
        {"dst_port"        , to_string(entry.dport)},
        {"protocol"        , entry.protocol},
        {"drop_reason"     , entry.drop_reason_str},
        {"drop_queue"      , to_string(value.drop_queue)},
        {"counter"         , to_string(value.counter)},
        {"stage"           , entry.stage},
        {"ingress_port"    , value.ingress_port_str},
        {"egress_port"     , value.egress_port_str},
        {"metadata"        , to_string(value.metadata)},
        {"start_timestamp" , to_string(start_timestamp)},
        {"last_timestamp"  , to_string(last_timestamp)},
    };

    m_counter_table->set(to_string(value.hash), fieldValues);
}

void MODCounter::updateCounter()
{
    uint64_t elapse_time = 0;
    uint64_t update_time = 0;
    struct timeval tv;

    gettimeofday(&tv, nullptr);

    auto it = m_entries.begin();
    while (it != m_entries.end()) {
        auto &key = it->first;
        auto &value = it->second;

        switch (value.status) {
        case TamModData::TAM_MOD_START:
            SWSS_LOG_DEBUG("MOD status change to ACTIVE.");
            value.status = TamModData::TAM_MOD_ACTIVE;
            break;

        case TamModData::TAM_MOD_ACTIVE:
            elapse_time = tv.tv_sec - value.last_timestamp.tv_sec;

            if (elapse_time > 1 ) {
                value.status = TamModData::TAM_MOD_INACTIVE;
                SWSS_LOG_DEBUG("MOD status change to INACTIVE.");
            }

            update_time = tv.tv_sec - value.update_db_timestamp.tv_sec;
            if (update_time > m_counter_update_time && value.update_db) {
                SWSS_LOG_DEBUG("ACTIVE: Update Counter DB.");
                updateCounterDb(key, value);
            }
            break;

        case TamModData::TAM_MOD_INACTIVE:
            elapse_time = tv.tv_sec - value.last_timestamp.tv_sec;

            if (elapse_time > m_counter_update_time && value.update_db) {
                SWSS_LOG_DEBUG("INACTIVE: Update Counter DB.");
                updateCounterDb(key, value);
            }

            if (elapse_time > m_timeout ) {
                value.status = TamModData::TAM_MOD_STOP;
                SWSS_LOG_DEBUG("MOD status change to STOP.");
            } else
                break;

        case TamModData::TAM_MOD_STOP:

            SWSS_LOG_DEBUG("DEL MOD data cache.");
            m_counter_table->del(to_string(value.hash));
            it = m_entries.erase(it);
            continue;

        default:
            SWSS_LOG_ERROR("Invalid MOD status type. Skipped.\n");
            break;
        }

        it++;
    }
}
