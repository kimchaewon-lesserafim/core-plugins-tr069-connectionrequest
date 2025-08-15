
MKDIR = $(shell which mkdir)
MACHINE ?= $(shell $(CC) -dumpmachine)
# build destination directories
OUTPUTDIR = ../output/$(MACHINE)
OBJDIR = $(OUTPUTDIR)

# TARGETS
TARGET = $(OBJDIR)/tr069-connectionrequest

# directories
# source directories
SRCDIR = .
INCDIRS = ../include $(STAGINGDIR)/usr/include/upnp
STAGING_LIBDIR = $(if $(STAGINGDIR), -L$(STAGINGDIR)/lib) $(if $(STAGINGDIR), -L$(STAGINGDIR)/usr/lib)

SOURCES = $(wildcard $(SRCDIR)/*.c)
OBJECTS = $(addprefix $(OBJDIR)/,$(notdir $(SOURCES:.c=.o)))

# compilation and linking flags
CFLAGS += -fPIC -g3 $(addprefix -I ,$(INCDIRS)) -Wall -Wextra -pedantic

LDFLAGS += -fPIC $(STAGING_LIBDIR) -lupnp -lixml -lamxb -lamxc -lamxp -lamxd -lamxm

# targets
all: pre $(TARGET)

pre:
	$(MKDIR) -p $(OBJDIR)

install: all
	$(INSTALL) -d -m 0755 $(DEST)/usr/bin/
	$(INSTALL) -p -m 0755 $(TARGET) $(DEST)/usr/bin/

$(TARGET): $(OBJECTS)
	$(CC) -o $@ $(OBJECTS) $(LDFLAGS)

-include $(OBJECTS:.o=.d)

$(OBJDIR)/%.o: $(SRCDIR)/%.c | $(OBJDIR)/
	$(CC) $(CFLAGS) -c -o $@ $<
	@$(CC) $(CFLAGS) -MM -MP -MT '$(@) $(@:.o=.d)' -MF $(@:.o=.d) $(<)

clean:
	rm -rf ../output/

.PHONY: all clean
