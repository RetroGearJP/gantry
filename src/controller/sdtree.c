/*
 * sdtree.c - --sdput and --sdget of folders, and --sdsync. See sdtree.h
 *
 * Copyright (c) 2026 the Gantry authors
 * SPDX-License-Identifier: MIT
 */
#include "sdtree.h"
#include "sdlink.h"
#include "sdget.h"
#include "sdpath.h"
#include "protocol.h"
#include "file.h"
#include "path.h"
#include "text.h"
#include "sys.h"
#include "msg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* Arrays and strings */

/* Make the array pItems, which now has ulCount items of ulItemSize bytes each, large enough for one more, and return
 * it. If there is not enough memory, prints that and returns NULL (pItems stays as it is) */
static void *make_room (void *pItems, size_t ulItemSize, size_t ulCount, size_t *pulAllocated)
{
	if (ulCount < *pulAllocated)
	{
		return pItems;
	}

	size_t ulAllocated = *pulAllocated ? *pulAllocated * 2 : 16;
	void *pNew = realloc (pItems, ulAllocated * ulItemSize);
	if (!pNew)
	{
		msg_error ("Not enough memory\n");
		return NULL;
	}
	*pulAllocated = ulAllocated;

	return pNew;
}

/* Copy pText to memory from malloc. If there is not enough memory, prints that and returns NULL */
static char *duplicate (const char *pText)
{
	size_t ulSize = strlen (pText) + 1;
	char *pCopy = malloc (ulSize);
	if (!pCopy)
	{
		msg_error ("Not enough memory\n");
		return NULL;
	}

	memcpy (pCopy, pText, ulSize);

	return pCopy;
}

/* Contents of folders (PC and SD card) */

/* One item in a folder (kept only during the walk) */
typedef struct
{
	char		*pName;
	int			bFolder;
	unsigned	nAttrib;		/* attributes on the SD card (SD_ATTR_*; 0 for the contents of a folder on the PC) */
}
TChild;

/* The contents of a folder. Everything is collected first and then handled one by one (no other command is sent
 * during the answer to 'L') */
typedef struct
{
	TChild	*pChildren;
	size_t	ulCount;
	size_t	ulAllocated;
}
TChildren;

/* Append to pList (neither sys_list_folder () nor 'L' returns "." and ".."). Returns 0 on success; if there is not
 * enough memory, prints that and returns -1 */
static int add_child (TChildren *pList, const char *pName, int bFolder, unsigned nAttrib)
{
	TChild *pChildren = make_room (pList->pChildren, sizeof *pChildren, pList->ulCount, &pList->ulAllocated);
	if (!pChildren)
	{
		return -1;
	}
	pList->pChildren = pChildren;

	TChild Child = {duplicate (pName), bFolder, nAttrib};
	if (!Child.pName)
	{
		return -1;
	}
	pChildren[pList->ulCount++] = Child;

	return 0;
}

static void free_children (TChildren *pList)
{
	for (size_t i = 0; i < pList->ulCount; i++)
	{
		free (pList->pChildren[i].pName);
	}
	free (pList->pChildren);
}

/* Sort by name (in byte order) */
static int compare_children (const void *p1, const void *p2)
{
	return strcmp (((const TChild *) p1)->pName, ((const TChild *) p2)->pName);
}

/* From sys_list_folder () (the contents of a folder on the PC) */
static int collect_local (void *pContext, const char *pName, int bFolder)
{
	return add_child (pContext, pName, bFolder, 0);
}

/* From sdlink_list () (the contents of a folder on the SD card) */
static int collect_remote (void *pContext, const TSdEntry *pEntry)
{
	return add_child (pContext, pEntry->pName, (pEntry->nAttrib & SD_ATTR_DIR) != 0, pEntry->nAttrib);
}

/* Store the path of pName in the folder pFolder on the PC in pLocal (SD_LOCAL_MAX + 1 characters). Returns 0 on
 * success; if it is too long, prints that and returns -1 (pWhat is the start of the error message) */
static int join_local (char *pLocal, const char *pFolder, const char *pName, const char *pWhat)
{
	if (path_join (pLocal, SD_LOCAL_MAX + 1, pFolder, pName) != 0)
	{
		msg_error ("%s: the path on this PC is too long: %s/%s\n", pWhat, pFolder, pName);
		return -1;
	}

	return 0;
}

/* Store the path of pName in the folder pFolder on the SD card in pRemote (SD_PATH_MAX + 1 characters). Returns 0 on
 * success; if it is too long, prints that and returns -1 (pWhat is the start of the error message) */
static int join_remote (char *pRemote, const char *pFolder, const char *pName, const char *pWhat)
{
	if (path_join (pRemote, SD_PATH_MAX + 1, pFolder, pName) != 0)
	{
		msg_error ("%s: the path is longer than %u characters: %s/%s\n", pWhat, SD_PATH_MAX, pFolder, pName);
		return -1;
	}

	return 0;
}

/* Preparing to write (--sdput, --sdsync) */

/* State during the walk through a folder on the PC */
typedef struct
{
	TSdTree			*pTree;
	const TOptions	*pOptions;
	const char		*pOption;		/* start of the error messages ("--sdput" or "--sdsync") */
}
TWalk;

static int walk_folder (const TWalk *pWalk, const char *pLocal, const char *pRemote);

/* Append an entry in the order to write (a file that is not written if bSkipped). Returns 0 on success; if there is
 * not enough memory, prints that and returns -1 */
static int add_entry (TSdTree *pTree, int bFolder, int bSkipped, const char *pLocal, const char *pRemote)
{
	TSdTreeEntry *pEntries = make_room (pTree->pEntries, sizeof *pEntries, pTree->ulCount, &pTree->ulAllocated);
	if (!pEntries)
	{
		return -1;
	}
	pTree->pEntries = pEntries;

	TSdTreeEntry Entry = {bFolder, bSkipped, duplicate (pLocal), duplicate (pRemote)};
	pEntries[pTree->ulCount++] = Entry;			/* appended even if the copies failed (sdtree_free () frees it) */

	return Entry.pLocal && Entry.pRemote ? 0 : -1;
}

/*
 * Read and check the file pLocal on the PC, and append it in the order to write (if it is empty, give a warning and
 * append it as an entry that is not written, so that --sdsync does not delete the same name on the SD card). Returns 0
 * on success
 */
static int check_file (const TWalk *pWalk, const char *pLocal, const char *pRemote)
{
	TFileData File;
	int nResult = sdput_prepare (&File, pWalk->pOptions, pWalk->pOption, pLocal, pRemote, 1);
	file_free (&File);
	if (nResult < 0)
	{
		return -1;
	}

	return add_entry (pWalk->pTree, 0, nResult > 0, pLocal, pRemote);
}

/* Check and append pChild in the folder pLocalFolder on the PC (pRemoteFolder on the SD card). Returns 0 on success */
static int walk_child (const TWalk *pWalk, const char *pLocalFolder, const char *pRemoteFolder,
                       const TChild *pChild)
{
	char Local[SD_LOCAL_MAX + 1];
	if (join_local (Local, pLocalFolder, pChild->pName, pWalk->pOption) != 0)
	{
		return -1;
	}

	if (!text_is_printable (pChild->pName, strlen (pChild->pName)))
	{
		msg_error ("%s: a name on the SD card can have only ASCII characters: %s\n", pWalk->pOption, Local);
		return -1;
	}

	char Remote[SD_PATH_MAX + 1];
	if (path_join (Remote, sizeof Remote, pRemoteFolder, pChild->pName) != 0)
	{
		msg_error ("%s: the path on the SD card would be longer than %u characters: %s\n", pWalk->pOption,
		           SD_PATH_MAX, Local);
		return -1;
	}

	return pChild->bFolder ? walk_folder (pWalk, Local, Remote) : check_file (pWalk, Local, Remote);
}

/* Walk through the folder pLocal on the PC (pRemote on the SD card) and its contents, by name. Returns 0 on success */
static int walk_folder (const TWalk *pWalk, const char *pLocal, const char *pRemote)
{
	if (add_entry (pWalk->pTree, 1, 0, pLocal, pRemote) != 0)
	{
		return -1;
	}

	TChildren Children = {NULL, 0, 0};
	int nResult = sys_list_folder (pLocal, collect_local, &Children);
	if (nResult == 0 && Children.ulCount > 1)
	{
		qsort (Children.pChildren, Children.ulCount, sizeof Children.pChildren[0], compare_children);
	}

	for (size_t i = 0; nResult == 0 && i < Children.ulCount; i++)
	{
		nResult = walk_child (pWalk, pLocal, pRemote, &Children.pChildren[i]);
	}

	free_children (&Children);

	return nResult;
}

int sdtree_prepare (TSdTree *pTree, const TOptions *pOptions, const TSdOp *pOp)
{
	/* Remove a separator at the end of REMOTE ("/" for the root folder stays) */
	char Remote[SD_PATH_MAX + 1];
	snprintf (Remote, sizeof Remote, "%s", pOp->Remote);
	size_t ulLength = strlen (Remote);
	while (ulLength > 1 && path_is_separator (Remote[ulLength - 1]))
	{
		Remote[--ulLength] = '\0';
	}

	/* Refuse "." and ".." */
	TWalk Walk = {pTree, pOptions, pOp->Type == SDOP_SYNC ? "--sdsync" : "--sdput"};
	if (ulLength > 1 && sdpath_check_file (Walk.pOption, Remote) != 0)
	{
		return -1;
	}

	return walk_folder (&Walk, pOp->Local, Remote);
}

void sdtree_free (TSdTree *pTree)
{
	for (size_t i = 0; i < pTree->ulCount; i++)
	{
		free (pTree->pEntries[i].pLocal);
		free (pTree->pEntries[i].pRemote);
	}
	free (pTree->pEntries);

	memset (pTree, 0, sizeof *pTree);
}

/* Writing (--sdput, --sdsync) */

/* Make the folder pEntry->pRemote on the SD card if it does not exist (nothing is done for the root folder or an
 * existing one). Returns 0 on success */
static int put_folder (TLink *pLink, const TSdTreeEntry *pEntry)
{
	if (strcmp (pEntry->pRemote, "/") == 0)
	{
		return 0;
	}

	TSdRemoteState State;
	if (sdlink_probe (pLink, pEntry->pRemote, &State, "SD card write") != 0)
	{
		return -1;
	}

	switch (State)
	{
	case SD_REMOTE_FOLDER:
		return 0;

	case SD_REMOTE_FILE:
		msg_error ("Not writing %s: %s is a file on the SD card, not a folder\n", pEntry->pLocal,
		           pEntry->pRemote);
		return -1;

	default:
		return sdlink_make_folder (pLink, pEntry->pRemote);
	}
}

/* Read the file again and write it (it was checked in sdtree_prepare ()). Returns 0 on success */
static int put_file (TSdSession *pSession, const TSdTreeEntry *pEntry)
{
	TFileData File;
	int nResult = file_read (&File, pEntry->pLocal, SD_BUFFER_SIZE);
	if (nResult < 0)
	{
		return -1;
	}

	if (nResult > 0 || File.ulSize == 0)
	{
		msg_error ("Not writing %s: it changed while gantry was running\n", pEntry->pLocal);
		nResult = -1;
	}
	else
	{
		nResult = sdput_put (pSession, pEntry->pLocal, pEntry->pRemote, &File);
	}

	file_free (&File);

	return nResult;
}

int sdtree_put (TSdSession *pSession, const TSdTree *pTree)
{
	int nResult = 0;
	for (size_t i = 0; nResult == 0 && i < pTree->ulCount; i++)
	{
		const TSdTreeEntry *pEntry = &pTree->pEntries[i];
		if (!pEntry->bSkipped)
		{
			nResult = pEntry->bFolder ? put_folder (pSession->pLink, pEntry) : put_file (pSession, pEntry);
		}
	}

	return nResult;
}

/* Deleting what is not on the PC (--sdsync) */

static int prune_folder (TLink *pLink, const TSdTree *pTree, const char *pFolder, int *pbKept);

/* 1 if pRemote is also on the PC (in the entries of pTree). Letters are not case-sensitive, the same as in FAT */
static int is_on_pc (const TSdTree *pTree, const char *pRemote)
{
	for (size_t i = 0; i < pTree->ulCount; i++)
	{
		if (strcasecmp (pTree->pEntries[i].pRemote, pRemote) == 0)
		{
			return 1;
		}
	}

	return 0;
}

/* Why --sdsync does not delete pChild on the SD card. NULL if it can be deleted (boot files are only in the root
 * folder, which --sdsync refuses) */
static const char *keep_reason (const TChild *pChild)
{
	/* The bootloader sends '?' for characters other than printable ASCII ('?' cannot be used in a FAT name), so no
	 * path can point to it */
	if (strchr (pChild->pName, '?'))
	{
		return "its name has characters other than printable ASCII";
	}

	if ((pChild->nAttrib & (SD_ATTR_READ_ONLY | SD_ATTR_SYSTEM)) != 0)
	{
		return "it is read-only or a system file";
	}

	return NULL;
}

/* Delete pChild in the folder pFolder on the SD card if it is not on the PC (a folder after its contents). If it is
 * a folder that is on the PC, go into it. Sets *pbKept to 1 if something was kept. Returns 0 on success */
static int prune_child (TLink *pLink, const TSdTree *pTree, const char *pFolder, const TChild *pChild, int *pbKept)
{
	char Remote[SD_PATH_MAX + 1];
	if (join_remote (Remote, pFolder, pChild->pName, "SD card delete") != 0)
	{
		return -1;
	}

	if (is_on_pc (pTree, Remote))
	{
		return pChild->bFolder ? prune_folder (pLink, pTree, Remote, pbKept) : 0;
	}

	const char *pReason = keep_reason (pChild);
	if (pReason)
	{
		msg_error ("Warning: not deleting %s%s; %s\n", Remote, pChild->bFolder ? "/" : "", pReason);
		*pbKept = 1;
		return 0;
	}

	if (pChild->bFolder)
	{
		int bKeptInside = 0;
		if (prune_folder (pLink, pTree, Remote, &bKeptInside) != 0)
		{
			return -1;
		}

		if (bKeptInside)
		{
			*pbKept = 1;
			return 0;				/* a folder that still has something in it is not deleted */
		}
	}

	return sdlink_delete (pLink, Remote);
}

/* Delete what is not on the PC in the folder pFolder on the SD card (prune_child ()). Returns 0 on success */
static int prune_folder (TLink *pLink, const TSdTree *pTree, const char *pFolder, int *pbKept)
{
	TChildren Children = {NULL, 0, 0};
	int nResult = sdlink_list (pLink, pFolder, 0, collect_remote, &Children);

	for (size_t i = 0; nResult == 0 && i < Children.ulCount; i++)
	{
		nResult = prune_child (pLink, pTree, pFolder, &Children.pChildren[i], pbKept);
	}

	free_children (&Children);

	return nResult;
}

int sdtree_prune (TLink *pLink, const TSdTree *pTree)
{
	int bKept = 0;

	return prune_folder (pLink, pTree, pTree->pEntries[0].pRemote, &bKept);
}

/* Reading (--sdget) */

/* Read pChild in the folder pRemoteFolder on the SD card into the folder pLocalFolder on the PC. Returns 0 on
 * success */
static int get_child (TLink *pLink, const char *pRemoteFolder, const char *pLocalFolder, const TChild *pChild)
{
	char Remote[SD_PATH_MAX + 1];
	char Local[SD_LOCAL_MAX + 1];
	if (   join_remote (Remote, pRemoteFolder, pChild->pName, "SD card read") != 0
	    || join_local (Local, pLocalFolder, pChild->pName, "--sdget") != 0)
	{
		return -1;
	}

	return pChild->bFolder ? sdtree_get (pLink, Remote, Local) : sdget_file (pLink, Remote, Local);
}

int sdtree_get (TLink *pLink, const char *pRemote, const char *pLocal)
{
	if (sys_make_folder (pLocal) != 0)
	{
		return -1;
	}

	TChildren Children = {NULL, 0, 0};
	int nResult = sdlink_list (pLink, pRemote, 0, collect_remote, &Children);

	for (size_t i = 0; nResult == 0 && i < Children.ulCount; i++)
	{
		nResult = get_child (pLink, pRemote, pLocal, &Children.pChildren[i]);
	}

	free_children (&Children);

	return nResult;
}
