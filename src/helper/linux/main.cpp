/*
 * AcreetionOS Media Writer
 * Copyright (C) 2026 Natalie <natalie@acreetionos.org>
 * Copyright (C) 2016 Martin Bříza <mbriza@redhat.com>
 *
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include <glib.h>
#include <locale.h>
#include <sys/prctl.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "restorejob.h"
#include "ventoyinstalljob.h"
#include "writejob.h"

int main(int argc, char *argv[])
{
    setlocale(LC_ALL, "");

    // If the frontend dies (crash, kill, app exit), do not leave a root helper
    // hanging on the device or writing in the background.
    prctl(PR_SET_PDEATHSIG, SIGTERM);

    if (argc == 3 && strcmp(argv[1], "restore") == 0)
        return runRestoreJob(argv[2]);

    if (argc == 4 && strcmp(argv[1], "write") == 0)
        return runWriteJob(argv[2], argv[3]);

    if (argc == 5 && strcmp(argv[1], "ventoy-install") == 0)
        return runVentoyJob(argv[3], argv[2], strcmp(argv[4], "gpt") == 0);

    if (argc == 4 && strcmp(argv[1], "ventoy-install") == 0)
        return runVentoyJob(nullptr, argv[2], strcmp(argv[3], "gpt") == 0);

    fprintf(stderr, "Helper: Wrong arguments entered\n");
    return 1;
}
