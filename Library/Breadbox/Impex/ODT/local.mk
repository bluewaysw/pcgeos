# Copyright 2026 JMGeithain
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

# ODT translator. The system make rules (SYSMAKEFILE) build the library from
# odt.gp, manager.asm and the .goc files.
#
# odtscan.c is included by imptproc.goc and must not become an object of its
# own (duplicate symbols when linking). But mkmf enters every .c file into
# the OBJS line of the generated Makefile, so odtscan.obj is filtered out
# again here (as in Library/WebpLib/local.mk). EOBJS and GOBJS are the EC
# and GCM variants derived by geos.mk before and have to be filtered in the
# same way. So the Makefile stays pure mkmf output. The same applies to the
# export core gwexp.c, gwodt.c and gwutil.c, included by exptproc.goc.
OBJS := $(OBJS:Nodtscan.obj:Ngwexp.obj:Ngwodt.obj:Ngwutil.obj)
EOBJS := $(EOBJS:Nodtscan.eobj:Ngwexp.eobj:Ngwodt.eobj:Ngwutil.eobj)
GOBJS := $(GOBJS:Nodtscan.gobj:Ngwexp.gobj:Ngwodt.gobj:Ngwutil.gobj)
#include <$(SYSMAKEFILE)>
# Flags for the GOC compiler: -L odt names the library, see odt.gp.
XGOCFLAGS = -L odt
