#include "configuration.h"

#include <schema.h>

#include "select.h"

#define MUTEX std::unique_lock<std::mutex> _lock(m_mutex);
#define MUTEX_UNLOCK _lock.unlock();

#define DEFAULT_SELECT_TIMEOUT 5000

Configuration::Configuration()
{
    vector<FieldValueTuple> temp;

    m_app_db = shared_ptr<DBConnector>(new DBConnector("APPL_DB", 0));
    m_app_tam_table= unique_ptr<Table>(new Table(m_app_db.get(), APP_TAM_DROPMONITOR_TABLE));

    m_dm_subtable= new SubscriberStateTable(m_app_db.get(), APP_TAM_DROPMONITOR_TABLE);

    if (m_app_tam_table->get("global", temp)) {

        for (auto it : temp) {
            const auto &field = fvField(it);
            const auto &value = fvValue(it);

            if (field == "aging-interval")
                m_aging_time = stoi(value);
            else if (field == "poll-interval")
                m_counter_poll = stoi(value);
        }
    }

    startThread();
}

Configuration::~Configuration(void)
{
    SWSS_LOG_ENTER();

    endThread();

    delete m_dm_subtable;
    m_dm_subtable = nullptr;
}

void Configuration::startThread()
{
    SWSS_LOG_ENTER();

    m_run_config_thread = true;

    m_config_thread = std::make_shared<std::thread>(&Configuration::configThreadFunc, this);

    pthread_setname_np(m_config_thread->native_handle(), "ModConfigThread");

    SWSS_LOG_INFO("TAM Counter thread started");
}

void Configuration::endThread(void)
{
    SWSS_LOG_ENTER();

    MUTEX;

    if (!m_run_config_thread)
    {
        return;
    }

    m_run_config_thread = false;


    if (m_config_thread != nullptr)
    {
        auto count_thread = std::move(m_config_thread);

        MUTEX_UNLOCK; // NOTE: explicit unlock before join to not cause deadlock

        SWSS_LOG_INFO("Wait for TAM config thread to end");

        count_thread->join();
    }

    SWSS_LOG_INFO("TAM config thread ended");
}

void Configuration::handleDmCfgChange(KeyOpFieldsValuesTuple &entry)
{
    auto values = kfvFieldsValues(entry);
    auto key = kfvKey(entry);
    auto op = kfvOp(entry);

    SWSS_LOG_DEBUG("key = %s, op = %s", key.c_str(), op.c_str());

    if (op == SET_COMMAND)
    {
        for (auto it : values) {
            const auto &field = fvField(it);
            const auto &value = fvValue(it);

            if (field == "aging-interval")
                m_aging_time = stoi(value);
            else if (field == "poll-interval")
                m_counter_poll = stoi(value);
        }

        SWSS_LOG_DEBUG("m_aging_time = %d, m_counter_poll = %d", m_aging_time, m_counter_poll);
    }
    else if (op == DEL_COMMAND)
    {
        m_aging_time = 60;
        m_counter_poll = 1;
    }
    else
    {
        SWSS_LOG_INFO("Ivalid operation.");
    }
}

void Configuration::configThreadFunc()
{
    try
    {
        Select s;
        s.addSelectable(m_dm_subtable);

        while (m_run_config_thread)
        {
            Selectable *temps;
            int ret = s.select(&temps, DEFAULT_SELECT_TIMEOUT);

            if (ret == Select::ERROR)
            {
                SWSS_LOG_ERROR("Error had been returned in select: %d", ret);
                continue;
            }
            else if (ret == Select::TIMEOUT)
            {
                continue;
            }
            else if (ret != Select::OBJECT)
            {
                SWSS_LOG_ERROR("Unknown return value from Select %d", ret);
                continue;
            }

            if (temps == (Selectable *)m_dm_subtable)
            {
                std::deque<KeyOpFieldsValuesTuple> entries;
                m_dm_subtable->pops(entries);

                for (auto entry: entries)
                {
                    handleDmCfgChange(entry);
                }
            }
            else
            {
                SWSS_LOG_ERROR("Unknown object returned by select, fd:%d", temps->getFd());
                continue;
            }
        }
    }
    catch (const std::exception& e)
    {
        SWSS_LOG_ERROR("Exception \"%s\"  had been thrown in daemon" , e.what());
    }
}

uint32_t Configuration::getAgingTime() const
{
    return m_aging_time;
}

uint32_t Configuration::getCounterPoll() const
{
    return m_counter_poll;
}
