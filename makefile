# targets
all:
	$(MAKE) -C src all

clean:
	$(MAKE) -C src clean

install: all
	$(MAKE) -C src install

package: all
	$(MAKE) -C packages
