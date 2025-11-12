#include "event.h"

#include <logger.h>
#include <csignal>

using namespace swss;

EventHandler::~EventHandler()
{
    if (m_base) {
        event_base_free(m_base);
    }

    for (auto event : m_events) {
        event_free(event);
    }
}

bool EventHandler::init()
{
    SWSS_LOG_ENTER();

    m_base = event_base_new();
    if (!m_base) {
        SWSS_LOG_ERROR("Failed to create event base");
        return false;
    }

    return true;
}

bool EventHandler::startEventLoop()
{
    if (!m_base) {
        SWSS_LOG_ERROR("Event base is not initialized");
        return false;
    }

    if (event_base_dispatch(m_base) == -1) {
        SWSS_LOG_ERROR("Failed to start event loop");
        return false;
    }

    return true;
}

bool EventHandler::addEvent(int fd, short events, event_callback_fn callback, void* arg)
{
    if (!m_base) {
        SWSS_LOG_ERROR("Event base is not initialized");
        return false;
    }

    struct event* event = event_new(m_base, fd, events, callback, arg);
    if (!event) {
        SWSS_LOG_ERROR("Failed to create event");
        return false;
    }

    if (event_add(event, nullptr) < 0) {
        SWSS_LOG_ERROR("Failed to add event");
        event_free(event);
        return false;
    }

    m_events.push_back(event);

    return true;
}

void EventHandler::stopEventLoop()
{
    if (m_base) {
        event_base_loopexit(m_base, nullptr);
    }
}
