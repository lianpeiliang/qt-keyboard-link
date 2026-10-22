TEMPLATE = subdirs
SUBDIRS = server client tests
tests.depends = server client
