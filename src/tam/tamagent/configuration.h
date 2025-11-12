#ifndef CONFIGURATION_H
#define CONFIGURATION_H

#include <dbconnector.h>
#include <table.h>
#include <subscriberstatetable.h>

#include <cstdint>
#include <string>

using namespace std;
using namespace swss;

class Configuration {
public:
    Configuration();
    virtual ~Configuration();

    uint32_t getAgingTime() const;
    uint32_t getCounterPoll() const;

private:
    void startThread();
    void endThread();
    void configThreadFunc();
    void handleDmCfgChange(KeyOpFieldsValuesTuple &entry);

    // Ref: https://docs.corp.kuaishou.com/d/home/fcAByf8kKiEhbb0D4iDh1cekX#section=h.mhlw8eurfza7
    // APPL_DB
    shared_ptr<DBConnector> m_app_db;
    unique_ptr<Table> m_app_tam_table;
    SubscriberStateTable *m_dm_subtable;

    uint32_t m_aging_time = 60;  // seconds
    uint32_t m_counter_poll = 1; // seconds

    // Thread
    bool m_run_config_thread;
    std::shared_ptr<std::thread> m_config_thread;
    std::mutex m_mutex;
};

#endif // CONFIGURATION_H
