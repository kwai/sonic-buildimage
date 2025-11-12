#ifndef EVENT_H
#define EVENT_H

#include <vector>
#include <event2/event.h>

class EventHandler {
public:
    EventHandler() : m_base(nullptr) {}

    ~EventHandler();

    bool init();

    bool addEvent(int fd, short events, event_callback_fn callback, void* arg);

    bool startEventLoop();
    void stopEventLoop();

private:
    struct event_base *m_base;
    std::vector<struct event*> m_events;
};

#endif // EVENT_H
