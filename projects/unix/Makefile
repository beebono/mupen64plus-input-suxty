#/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
# *   mupen64plus-input-suxty - Makefile                                    *
# *   Mupen64Plus homepage: https://mupen64plus.org/                        *
# *                                                                         *
# *   This program is free software; you can redistribute it and/or modify  *
# *   it under the terms of the GNU General Public License as published by  *
# *   the Free Software Foundation; either version 2 of the License, or     *
# *   (at your option) any later version.                                   *
# *                                                                         *
# *   This program is distributed in the hope that it will be useful,       *
# *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
# *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
# *   GNU General Public License for more details.                          *
# *                                                                         *
# *   You should have received a copy of the GNU General Public License     *
# *   along with this program; if not, write to the                         *
# *   Free Software Foundation, Inc.,                                       *
# *   51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.          *
# * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */

UNAME ?= $(shell uname -s)
ifneq ("$(UNAME)","Linux")
  $(error mupen64plus-input-suxty targets Linux (found "$(UNAME)"))
endif

SRCDIR = ../../src
# BUNDLE=1: static archive for the single-binary bundle (symbols prefixed suxty_)
BUNDLEDIR ?= $(firstword $(wildcard ../../../../bundle ../../../mupen64plus-pow2/bundle))
ifeq ($(BUNDLE), 1)
  POSTFIX := $(POSTFIX)-bundle
endif
OBJDIR = _objp$(POSTFIX)

OPTFLAGS ?= -O3
WARNFLAGS ?= -Wall -Wextra

CFLAGS += -std=gnu11 -D_GNU_SOURCE $(OPTFLAGS) $(WARNFLAGS) -I$(SRCDIR) -pthread
LDLIBS += -pthread -ldl -lm

ifeq ($(origin SDL_CFLAGS) $(origin SDL_LDLIBS), undefined undefined)
  ifeq ($(origin PKG_CONFIG), undefined)
    PKG_CONFIG = $(if $(shell which $(CROSS_COMPILE)pkg-config 2>/dev/null),$(CROSS_COMPILE)pkg-config,pkg-config)
  endif
  ifeq ($(shell $(PKG_CONFIG) --modversion sdl2 2>/dev/null),)
    $(error No SDL2 development libraries found! Set SDL_CFLAGS and SDL_LDLIBS, or PKG_CONFIG)
  endif
  SDL_CFLAGS += $(shell $(PKG_CONFIG) --cflags sdl2)
  SDL_LDLIBS += $(shell $(PKG_CONFIG) --libs sdl2)
endif
CFLAGS += $(SDL_CFLAGS)
LDLIBS += $(SDL_LDLIBS)

ifeq ($(BIG_ENDIAN), 1)
  CFLAGS += -DM64P_BIG_ENDIAN
endif

ifneq ("$(APIDIR)","")
  CFLAGS += "-I$(APIDIR)"
else
  TRYDIR = ../../../mupen64plus-core-dento/src/api
  ifneq ("$(wildcard $(TRYDIR)/m64p_types.h)","")
    CFLAGS += -I$(TRYDIR)
  else
    TRYDIR = /usr/local/include/mupen64plus
    ifneq ("$(wildcard $(TRYDIR)/m64p_types.h)","")
      CFLAGS += -I$(TRYDIR)
    else
      TRYDIR = /usr/include/mupen64plus
      ifneq ("$(wildcard $(TRYDIR)/m64p_types.h)","")
        CFLAGS += -I$(TRYDIR)
      else
        $(error Mupen64Plus API header files not found! Use makefile parameter APIDIR to force a location.)
      endif
    endif
  endif
endif

ifneq ($(findstring $(MAKEFLAGS),s),s)
ifndef V
	Q_CC  = @echo '    CC  '$@;
	Q_LD  = @echo '    LD  '$@;
endif
endif

CC        = $(CROSS_COMPILE)gcc
RM       ?= rm -f
INSTALL  ?= install
MKDIR    ?= mkdir -p
COMPILE.c = $(Q_CC)$(CC) $(CFLAGS) $(CPPFLAGS) $(TARGET_ARCH) -c

ifeq ($(PREFIX),)
  PREFIX := /usr/local
endif
ifeq ($(LIBDIR),)
  LIBDIR := $(PREFIX)/lib
endif
ifeq ($(PLUGINDIR),)
  PLUGINDIR := $(LIBDIR)/mupen64plus
endif

ifeq ($(DEBUG),1)
  CFLAGS += -g
  INSTALL_STRIP_FLAG ?=
else
  INSTALL_STRIP_FLAG ?= -s
endif

# only the plugin API is exported (-fvisibility=hidden + EXPORT); -Bsymbolic stops the plugin interposing or being interposed
SOURCE = \
	$(SRCDIR)/audio.c \
	$(SRCDIR)/autosave.c \
	$(SRCDIR)/cfg.c \
	$(SRCDIR)/core_interface.c \
	$(SRCDIR)/debug.c \
	$(SRCDIR)/filewatch.c \
	$(SRCDIR)/optif.c \
	$(SRCDIR)/font_data.c \
	$(SRCDIR)/gl.c \
	$(SRCDIR)/inifile.c \
	$(SRCDIR)/inputfilter.c \
	$(SRCDIR)/menu.c \
	$(SRCDIR)/menu_av.c \
	$(SRCDIR)/menu_ctl.c \
	$(SRCDIR)/osal_files_unix.c \
	$(SRCDIR)/pad.c \
	$(SRCDIR)/padmap.c \
	$(SRCDIR)/plugin_api.c \
	$(SRCDIR)/quitarm.c \
	$(SRCDIR)/remap.c \
	$(SRCDIR)/session.c \
	$(SRCDIR)/signals.c \
	$(SRCDIR)/states.c \
	$(SRCDIR)/toast.c \
	$(SRCDIR)/ui.c \
	$(SRCDIR)/uinav.c \
	$(SRCDIR)/uitext.c \
	$(SRCDIR)/video.c \
	$(SRCDIR)/voice.c \
	$(SRCDIR)/vru.c \
	$(SRCDIR)/vru_words_en.c \
	$(SRCDIR)/vru_phrases_en.c

OBJECTS := $(patsubst $(SRCDIR)/%.c, $(OBJDIR)/%.o, $(filter %.c, $(SOURCE)))
$(shell $(MKDIR) $(OBJDIR))

# VOICE=1 (default): the VRU microphone mode, with PocketSphinx (ext/pocketsphinx, BSD) compiled in; its global
# symbols get a psx_ prefix (src/voice/psx-rename.h). VOICE=0 leaves it out (pad list only).
VOICE ?= 1
PSXDIR = $(SRCDIR)/../ext/pocketsphinx
ifeq ($(VOICE), 1)
  PSX_SRC = \
	acmod.c \
	allphone_search.c \
	bin_mdef.c \
	common_audio/vad/vad_gmm.c \
	common_audio/vad/webrtc_vad.c \
	common_audio/vad/vad_filterbank.c \
	common_audio/vad/vad_core.c \
	common_audio/vad/vad_sp.c \
	common_audio/signal_processing/division_operations.c \
	common_audio/signal_processing/resample_48khz.c \
	common_audio/signal_processing/resample.c \
	common_audio/signal_processing/resample_fractional.c \
	common_audio/signal_processing/downsample_fast.c \
	common_audio/signal_processing/min_max_operations.c \
	common_audio/signal_processing/cross_correlation.c \
	common_audio/signal_processing/vector_scaling_operations.c \
	common_audio/signal_processing/resample_by_2_internal.c \
	common_audio/signal_processing/energy.c \
	common_audio/signal_processing/spl_inl.c \
	common_audio/signal_processing/get_scaling_square.c \
	dict2pid.c \
	dict.c \
	fe/fe_sigproc.c \
	fe/fixlog.c \
	fe/fe_warp_inverse_linear.c \
	fe/fe_noise.c \
	fe/fe_warp.c \
	fe/fe_interface.c \
	fe/fe_warp_affine.c \
	fe/yin.c \
	fe/fe_warp_piecewise_linear.c \
	feat/cmn.c \
	feat/agc.c \
	feat/cmn_live.c \
	feat/feat.c \
	feat/lda.c \
	fsg_history.c \
	fsg_lextree.c \
	fsg_search.c \
	hmm.c \
	kws_detections.c \
	kws_search.c \
	lm/lm_trie_quant.c \
	lm/ngram_model_trie.c \
	lm/fsg_model.c \
	lm/jsgf.c \
	lm/ngram_model_set.c \
	lm/ngrams_raw.c \
	lm/jsgf_scanner.c \
	lm/bitarr.c \
	lm/ngram_model.c \
	lm/lm_trie.c \
	lm/jsgf_parser.c \
	mdef.c \
	ms_gauden.c \
	ms_mgau.c \
	ms_senone.c \
	ngram_search.c \
	ngram_search_fwdflat.c \
	ngram_search_fwdtree.c \
	phone_loop_search.c \
	pocketsphinx.c \
	ps_alignment.c \
	ps_config.c \
	ps_endpointer.c \
	ps_lattice.c \
	ps_mllr.c \
	ps_vad.c \
	ptm_mgau.c \
	s2_semi_mgau.c \
	state_align_search.c \
	tmat.c \
	util/strfuncs.c \
	util/dtoa.c \
	util/case.c \
	util/filename.c \
	util/slamch.c \
	util/cmd_ln.c \
	util/blas_lite.c \
	util/blkarray_list.c \
	util/vector.c \
	util/mmio.c \
	util/hash_table.c \
	util/err.c \
	util/ckd_alloc.c \
	util/slapack_lite.c \
	util/matrix.c \
	util/bio.c \
	util/heap.c \
	util/priority_queue.c \
	util/bitvec.c \
	util/profile.c \
	util/errno.c \
	util/logmath.c \
	util/glist.c \
	util/f2c_lite.c \
	util/listelem_alloc.c \
	util/pio.c \
	util/genrand.c \
	util/soundfiles.c
  OBJECTS += $(patsubst %.c, $(OBJDIR)/psx/%.o, $(PSX_SRC))
  CFLAGS += -DSUXTY_VOICE=1 -I$(SRCDIR)/voice -I$(PSXDIR)/include
  PSX_CFLAGS = -w -DHAVE_CONFIG_H -I$(PSXDIR)/src -include $(SRCDIR)/voice/psx-rename.h
endif

ifeq ($(BUNDLE), 1)
  TARGET = libsuxty.a
  PLUGIN_CFLAGS  = -fPIC -fvisibility=hidden -include $(BUNDLEDIR)/rename-suxty.h
else
  TARGET = mupen64plus-input-suxty$(POSTFIX).so
  PLUGIN_CFLAGS  = -fPIC -fvisibility=hidden
  PLUGIN_LDFLAGS = -shared -Wl,-Bsymbolic -Wl,--exclude-libs,ALL
endif

targets:
	@echo "mupen64plus-input-suxty makefile."
	@echo "  Targets:"
	@echo "    all            == Build the plugin, mupen64plus-input-suxty.so"
	@echo "    check          == build and run the unit tests (N64 mapping model, config layers and migration, foir interface, grid navigation, menu text formatting, quit logic, signal flags, auto-save safety net, inotify watcher)"
	@echo "    clean          == remove object files and build products"
	@echo "    rebuild        == clean and re-build all"
	@echo "    install        == Install the plugin into PLUGINDIR"
	@echo "    uninstall      == Uninstall it"
	@echo "  Options:"
	@echo "    APIDIR=path    == path to find Mupen64Plus Core headers"
	@echo "    CROSS_COMPILE=prefix == toolchain prefix, e.g. aarch64-linux-gnu-"
	@echo "    SDL_CFLAGS / SDL_LDLIBS == SDL2 flags when pkg-config can't supply them (cross builds)"
	@echo "    VOICE=0        == leave out the VRU microphone mode (PocketSphinx)"
	@echo "    OPTFLAGS=flags == compiler optimization (default: -O3)"
	@echo "    WARNFLAGS=flag == compiler warning levels (default: -Wall -Wextra)"
	@echo "    BUNDLE=1       == build libsuxty.a for the static single-binary bundle (renamed symbols)"
	@echo "    POSTFIX=name   == String added to the name of the the build (default: '')"
	@echo "    PREFIX=path    == install/uninstall prefix (default: /usr/local)"
	@echo "    PLUGINDIR=path == where the plugin is installed (default: PREFIX/lib/mupen64plus)"
	@echo "    DEBUG=1        == add debugging symbols"
	@echo "    V=1            == show verbose compiler output"

all: $(TARGET)

plugin: all

clean:
	$(RM) -r $(OBJDIR) $(TARGET) libsuxty.a test_voice test_padmap test_cfg test_optif test_autosave test_uinav test_uitext test_quitarm test_signals fake_foir.so fake_altru.so

rebuild: clean all

install: $(TARGET)
	$(INSTALL) -d "$(DESTDIR)$(PLUGINDIR)"
	$(INSTALL) -m 0644 $(INSTALL_STRIP_FLAG) $(TARGET) "$(DESTDIR)$(PLUGINDIR)/mupen64plus-input-suxty.so"

uninstall:
	$(RM) "$(DESTDIR)$(PLUGINDIR)/mupen64plus-input-suxty.so"

CFLAGS += -MD -MP
-include $(OBJECTS:.o=.d)

$(OBJDIR)/%.o: $(SRCDIR)/%.c
	@$(MKDIR) $(dir $@)
	$(COMPILE.c) $(PLUGIN_CFLAGS) -o $@ $<

# its own config.h before the core API's
$(OBJDIR)/psx/%.o: $(PSXDIR)/src/%.c
	@$(MKDIR) $(dir $@)
	$(Q_CC)$(CC) -I$(SRCDIR)/voice $(CFLAGS) $(CPPFLAGS) $(TARGET_ARCH) -c $(PLUGIN_CFLAGS) $(PSX_CFLAGS) -o $@ $<

ifeq ($(BUNDLE), 1)
$(TARGET): $(OBJECTS)
	@echo '    AR  '$@
	@$(RM) $@
	@$(CROSS_COMPILE)$(if $(AR_LTO),$(AR_LTO),ar) rcs $@ $^
else
$(TARGET): $(OBJECTS)
	$(Q_LD)$(CC) $(CFLAGS) $(PLUGIN_CFLAGS) $(PLUGIN_LDFLAGS) $^ $(LDLIBS) -o $@
endif

# not part of check: needs the voice data (ext/pocketsphinx model + data/voice) and recorded clips
test_voice: $(SRCDIR)/../tools/test_voice.c $(SRCDIR)/voice.c $(filter $(OBJDIR)/psx/%, $(OBJECTS))
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 -DSUXTY_VOICE=1 -I$(SRCDIR) $(filter -I%,$(CFLAGS)) $(SDL_CFLAGS) -o $@ $^ $(SDL_LDLIBS) -lm -pthread

check: test_padmap test_cfg test_optif fake_foir.so fake_altru.so test_autosave test_uinav test_uitext test_quitarm test_signals
	./test_padmap
	./test_cfg
	./test_uinav
	./test_uitext
	./test_quitarm
	./test_signals
	./test_optif ./fake_foir.so ./fake_altru.so
	./test_autosave

test_padmap: $(SRCDIR)/../tools/test_padmap.c $(SRCDIR)/padmap.c $(SRCDIR)/inifile.c
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 $(WARNFLAGS) -I$(SRCDIR) $(filter -I%,$(CFLAGS)) $(SDL_CFLAGS) -fsanitize=address,undefined -o $@ $^ $(SDL_LDLIBS) -lm

test_cfg: $(SRCDIR)/../tools/test_cfg.c $(SRCDIR)/cfg.c $(SRCDIR)/inifile.c $(SRCDIR)/pad.c $(SRCDIR)/padmap.c $(SRCDIR)/osal_files_unix.c
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 $(WARNFLAGS) -I$(SRCDIR) $(filter -I%,$(CFLAGS)) $(SDL_CFLAGS) -fsanitize=address,undefined -o $@ $^ $(SDL_LDLIBS) -lm

test_optif: $(SRCDIR)/../tools/test_optif.c $(SRCDIR)/optif.c $(SRCDIR)/cfg.c $(SRCDIR)/inifile.c $(SRCDIR)/pad.c $(SRCDIR)/padmap.c $(SRCDIR)/osal_files_unix.c
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 $(WARNFLAGS) -I$(SRCDIR) $(filter -I%,$(CFLAGS)) $(SDL_CFLAGS) -fsanitize=address,undefined -o $@ $^ $(SDL_LDLIBS) -lm -ldl

test_uinav: $(SRCDIR)/../tools/test_uinav.c $(SRCDIR)/uinav.c
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 $(WARNFLAGS) -I$(SRCDIR) -fsanitize=address,undefined -o $@ $^

test_uitext: $(SRCDIR)/../tools/test_uitext.c $(SRCDIR)/uitext.c
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 $(WARNFLAGS) -I$(SRCDIR) -fsanitize=address,undefined -o $@ $^

test_quitarm: $(SRCDIR)/../tools/test_quitarm.c $(SRCDIR)/quitarm.c
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 $(WARNFLAGS) -I$(SRCDIR) -fsanitize=address,undefined -o $@ $^

test_signals: $(SRCDIR)/../tools/test_signals.c $(SRCDIR)/signals.c
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 $(WARNFLAGS) -I$(SRCDIR) -fsanitize=address,undefined -o $@ $^

test_autosave: $(SRCDIR)/../tools/test_autosave.c $(SRCDIR)/autosave.c $(SRCDIR)/filewatch.c
	$(CC) -std=gnu11 -D_GNU_SOURCE -O1 $(WARNFLAGS) -I$(SRCDIR) -fsanitize=address,undefined -o $@ $^ -lz

fake_foir.so: $(SRCDIR)/../tools/fake_foir.c $(SRCDIR)/foir_suxty.h
	$(CC) -std=gnu11 -O1 -Wall -Wextra -fPIC -shared -I$(SRCDIR) -o $@ $<

fake_altru.so: $(SRCDIR)/../tools/fake_altru.c $(SRCDIR)/altru_suxty.h
	$(CC) -std=gnu11 -O1 -Wall -Wextra -fPIC -shared -I$(SRCDIR) -o $@ $<

.PHONY: all plugin clean rebuild install uninstall targets check
