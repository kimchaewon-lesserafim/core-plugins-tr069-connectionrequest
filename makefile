COMPONENT = tr069-connectionrequest
INITDIR ?= /etc/init.d

# targets
all:
	$(MAKE) -C src all

clean:
	$(MAKE) -C src clean

install: all
	$(INSTALL) -D -p -m 0755 scripts/$(COMPONENT).sh $(DEST)$(INITDIR)/$(COMPONENT)
	$(MAKE) -C src install

package: all
	$(MAKE) -C packages
