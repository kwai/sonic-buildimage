INCLUDES = -I $(top_srcdir)/lib \
           -I $(top_srcdir)


tamdir = $(datadir)/tam

bin_PROGRAMS = tamagent

if DEBUG
DBGFLAGS = -ggdb -DDEBUG
else
DBGFLAGS = -g -DNDEBUG
endif

tamagent_SOURCES = \
            main.cpp \
            event.cpp \
            configuration.cpp \
            packet_capturer.cpp \
            tam_counter.cpp \
            netlinkclient.cpp

tamagent_CFLAGS = $(DBGFLAGS) $(AM_CFLAGS) $(CFLAGS_COMMON) $(CFLAGS_ASAN)
tamagent_CPPFLAGS = $(DBGFLAGS) $(AM_CFLAGS) $(CFLAGS_COMMON) $(CFLAGS_ASAN)
tamagent_LDADD = $(LDFLAGS_ASAN) -lpthread -lswsscommon -levent -lpcap -lnl-3 -lnl-genl-3

if ASAN_ENABLED
tamagent_SOURCES += $(top_srcdir)/lib/asan.cpp
endif

if GCOV_ENABLED
tamagent_LDADD += -lgcovpreload
endif
