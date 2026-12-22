/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

/*****************************************************************************
 * name:		be_aas_file.c
 *
 * desc:		AAS file loading/writing
 *
 * $Archive: /MissionPack/code/botlib/be_aas_file.c $
 *
 *****************************************************************************/

#include "../qcommon/q_shared.h"
#include "l_memory.h"
#include "l_script.h"
#include "l_precomp.h"
#include "l_struct.h"
#include "l_libvar.h"
#include "l_utils.h"
#include "aasfile.h"
#include "botlib.h"
#include "be_aas.h"
#include "be_aas_funcs.h"
#include "be_interface.h"
#include "be_aas_def.h"

//#define AASFILEDEBUG

//===========================================================================
//
// Parameter:				-
// Returns:					-
// Changes Globals:		-
//===========================================================================
static void AAS_SwapAASData(void)
{
	int i, j;
	//bounding boxes
	for (i = 0; i < aasworld.numbboxes; i++)
	{
		aasworld.bboxes[i].presencetype = LittleLong(aasworld.bboxes[i].presencetype);
		aasworld.bboxes[i].flags = LittleLong(aasworld.bboxes[i].flags);
		for (j = 0; j < 3; j++)
		{
			aasworld.bboxes[i].mins[j] = LittleFloat(aasworld.bboxes[i].mins[j]);
			aasworld.bboxes[i].maxs[j] = LittleFloat(aasworld.bboxes[i].maxs[j]);
		} //end for
	} //end for
	//vertexes
	for (i = 0; i < aasworld.numvertexes; i++)
	{
		for (j = 0; j < 3; j++)
			aasworld.vertexes[i][j] = LittleFloat(aasworld.vertexes[i][j]);
	} //end for
	//planes
	for (i = 0; i < aasworld.numplanes; i++)
	{
		for (j = 0; j < 3; j++)
			aasworld.planes[i].normal[j] = LittleFloat(aasworld.planes[i].normal[j]);
		aasworld.planes[i].dist = LittleFloat(aasworld.planes[i].dist);
		aasworld.planes[i].type = LittleLong(aasworld.planes[i].type);
	} //end for
	//edges
	for (i = 0; i < aasworld.numedges; i++)
	{
		aasworld.edges[i].v[0] = LittleLong(aasworld.edges[i].v[0]);
		aasworld.edges[i].v[1] = LittleLong(aasworld.edges[i].v[1]);
	} //end for
	//edgeindex
	for (i = 0; i < aasworld.edgeindexsize; i++)
	{
		aasworld.edgeindex[i] = LittleLong(aasworld.edgeindex[i]);
	} //end for
	//faces
	for (i = 0; i < aasworld.numfaces; i++)
	{
		aasworld.faces[i].planenum = LittleLong(aasworld.faces[i].planenum);
		aasworld.faces[i].faceflags = LittleLong(aasworld.faces[i].faceflags);
		aasworld.faces[i].numedges = LittleLong(aasworld.faces[i].numedges);
		aasworld.faces[i].firstedge = LittleLong(aasworld.faces[i].firstedge);
		aasworld.faces[i].frontarea = LittleLong(aasworld.faces[i].frontarea);
		aasworld.faces[i].backarea = LittleLong(aasworld.faces[i].backarea);
	} //end for
	//face index
	for (i = 0; i < aasworld.faceindexsize; i++)
	{
		aasworld.faceindex[i] = LittleLong(aasworld.faceindex[i]);
	} //end for
	//convex areas
	for (i = 0; i < aasworld.numareas; i++)
	{
		aasworld.areas[i].areanum = LittleLong(aasworld.areas[i].areanum);
		aasworld.areas[i].numfaces = LittleLong(aasworld.areas[i].numfaces);
		aasworld.areas[i].firstface = LittleLong(aasworld.areas[i].firstface);
		for (j = 0; j < 3; j++)
		{
			aasworld.areas[i].mins[j] = LittleFloat(aasworld.areas[i].mins[j]);
			aasworld.areas[i].maxs[j] = LittleFloat(aasworld.areas[i].maxs[j]);
			aasworld.areas[i].center[j] = LittleFloat(aasworld.areas[i].center[j]);
		} //end for
	} //end for
	//area settings
	for (i = 0; i < aasworld.numareasettings; i++)
	{
		aasworld.areasettings[i].contents = LittleLong(aasworld.areasettings[i].contents);
		aasworld.areasettings[i].areaflags = LittleLong(aasworld.areasettings[i].areaflags);
		aasworld.areasettings[i].presencetype = LittleLong(aasworld.areasettings[i].presencetype);
		aasworld.areasettings[i].cluster = LittleLong(aasworld.areasettings[i].cluster);
		aasworld.areasettings[i].clusterareanum = LittleLong(aasworld.areasettings[i].clusterareanum);
		aasworld.areasettings[i].numreachableareas = LittleLong(aasworld.areasettings[i].numreachableareas);
		aasworld.areasettings[i].firstreachablearea = LittleLong(aasworld.areasettings[i].firstreachablearea);
	} //end for
	//area reachability
	for (i = 0; i < aasworld.reachabilitysize; i++)
	{
		aasworld.reachability[i].areanum = LittleLong(aasworld.reachability[i].areanum);
		aasworld.reachability[i].facenum = LittleLong(aasworld.reachability[i].facenum);
		aasworld.reachability[i].edgenum = LittleLong(aasworld.reachability[i].edgenum);
		for (j = 0; j < 3; j++)
		{
			aasworld.reachability[i].start[j] = LittleFloat(aasworld.reachability[i].start[j]);
			aasworld.reachability[i].end[j] = LittleFloat(aasworld.reachability[i].end[j]);
		} //end for
		aasworld.reachability[i].traveltype = LittleLong(aasworld.reachability[i].traveltype);
		aasworld.reachability[i].traveltime = LittleShort(aasworld.reachability[i].traveltime);
	} //end for
	//nodes
	for (i = 0; i < aasworld.numnodes; i++)
	{
		aasworld.nodes[i].planenum = LittleLong(aasworld.nodes[i].planenum);
		aasworld.nodes[i].children[0] = LittleLong(aasworld.nodes[i].children[0]);
		aasworld.nodes[i].children[1] = LittleLong(aasworld.nodes[i].children[1]);
	} //end for
	//cluster portals
	for (i = 0; i < aasworld.numportals; i++)
	{
		aasworld.portals[i].areanum = LittleLong(aasworld.portals[i].areanum);
		aasworld.portals[i].frontcluster = LittleLong(aasworld.portals[i].frontcluster);
		aasworld.portals[i].backcluster = LittleLong(aasworld.portals[i].backcluster);
		aasworld.portals[i].clusterareanum[0] = LittleLong(aasworld.portals[i].clusterareanum[0]);
		aasworld.portals[i].clusterareanum[1] = LittleLong(aasworld.portals[i].clusterareanum[1]);
	} //end for
	//cluster portal index
	for (i = 0; i < aasworld.portalindexsize; i++)
	{
		aasworld.portalindex[i] = LittleLong(aasworld.portalindex[i]);
	} //end for
	//cluster
	for (i = 0; i < aasworld.numclusters; i++)
	{
		aasworld.clusters[i].numareas = LittleLong(aasworld.clusters[i].numareas);
		aasworld.clusters[i].numreachabilityareas = LittleLong(aasworld.clusters[i].numreachabilityareas);
		aasworld.clusters[i].numportals = LittleLong(aasworld.clusters[i].numportals);
		aasworld.clusters[i].firstportal = LittleLong(aasworld.clusters[i].firstportal);
	} //end for
} //end of the function AAS_SwapAASData
//===========================================================================
// The retail directory has 14 typed arrays. Use one ordering for validation,
// I/O and cleanup so the on-disk stride and the in-memory count always agree.
template<typename Visit>
static bool AAS_VisitLumps(Visit visit)
{
	auto &w = aasworld;
	return visit(AASLUMP_BBOXES, w.bboxes, w.numbboxes) &&
		visit(AASLUMP_VERTEXES, w.vertexes, w.numvertexes) &&
		visit(AASLUMP_PLANES, w.planes, w.numplanes) &&
		visit(AASLUMP_EDGES, w.edges, w.numedges) &&
		visit(AASLUMP_EDGEINDEX, w.edgeindex, w.edgeindexsize) &&
		visit(AASLUMP_FACES, w.faces, w.numfaces) &&
		visit(AASLUMP_FACEINDEX, w.faceindex, w.faceindexsize) &&
		visit(AASLUMP_AREAS, w.areas, w.numareas) &&
		visit(AASLUMP_AREASETTINGS, w.areasettings, w.numareasettings) &&
		visit(AASLUMP_REACHABILITY, w.reachability, w.reachabilitysize) &&
		visit(AASLUMP_NODES, w.nodes, w.numnodes) &&
		visit(AASLUMP_PORTALS, w.portals, w.numportals) &&
		visit(AASLUMP_PORTALINDEX, w.portalindex, w.portalindexsize) &&
		visit(AASLUMP_CLUSTERS, w.clusters, w.numclusters);
}

void AAS_DumpAASData(void)
{
	AAS_VisitLumps([](int, auto *&data, int &count) {
		if (data) FreeMemory(data);
		data = nullptr;
		count = 0;
		return true;
	});
	aasworld.loaded = qfalse;
	aasworld.initialized = qfalse;
	aasworld.savefile = qfalse;
}

#ifdef AASFILEDEBUG
static void AAS_FileInfo(void)
{
	int i, n, optimized;

	botimport.Print(PRT_MESSAGE, "version = %d\n", AASVERSION);
	botimport.Print(PRT_MESSAGE, "numvertexes = %d\n", aasworld.numvertexes);
	botimport.Print(PRT_MESSAGE, "numplanes = %d\n", aasworld.numplanes);
	botimport.Print(PRT_MESSAGE, "numedges = %d\n", aasworld.numedges);
	botimport.Print(PRT_MESSAGE, "edgeindexsize = %d\n", aasworld.edgeindexsize);
	botimport.Print(PRT_MESSAGE, "numfaces = %d\n", aasworld.numfaces);
	botimport.Print(PRT_MESSAGE, "faceindexsize = %d\n", aasworld.faceindexsize);
	botimport.Print(PRT_MESSAGE, "numareas = %d\n", aasworld.numareas);
	botimport.Print(PRT_MESSAGE, "numareasettings = %d\n", aasworld.numareasettings);
	botimport.Print(PRT_MESSAGE, "reachabilitysize = %d\n", aasworld.reachabilitysize);
	botimport.Print(PRT_MESSAGE, "numnodes = %d\n", aasworld.numnodes);
	botimport.Print(PRT_MESSAGE, "numportals = %d\n", aasworld.numportals);
	botimport.Print(PRT_MESSAGE, "portalindexsize = %d\n", aasworld.portalindexsize);
	botimport.Print(PRT_MESSAGE, "numclusters = %d\n", aasworld.numclusters);
	//
	for (n = 0, i = 0; i < aasworld.numareasettings; i++)
	{
		if (aasworld.areasettings[i].areaflags & AREA_GROUNDED) n++;
	} //end for
	botimport.Print(PRT_MESSAGE, "num grounded areas = %d\n", n);
	//
	botimport.Print(PRT_MESSAGE, "planes size %d bytes\n", aasworld.numplanes * sizeof(aas_plane_t));
	botimport.Print(PRT_MESSAGE, "areas size %d bytes\n", aasworld.numareas * sizeof(aas_area_t));
	botimport.Print(PRT_MESSAGE, "areasettings size %d bytes\n", aasworld.numareasettings * sizeof(aas_areasettings_t));
	botimport.Print(PRT_MESSAGE, "nodes size %d bytes\n", aasworld.numnodes * sizeof(aas_node_t));
	botimport.Print(PRT_MESSAGE, "reachability size %d bytes\n", aasworld.reachabilitysize * sizeof(aas_reachability_t));
	botimport.Print(PRT_MESSAGE, "portals size %d bytes\n", aasworld.numportals * sizeof(aas_portal_t));
	botimport.Print(PRT_MESSAGE, "clusters size %d bytes\n", aasworld.numclusters * sizeof(aas_cluster_t));

	optimized = aasworld.numplanes * sizeof(aas_plane_t) +
					aasworld.numareas * sizeof(aas_area_t) +
					aasworld.numareasettings * sizeof(aas_areasettings_t) +
					aasworld.numnodes * sizeof(aas_node_t) +
					aasworld.reachabilitysize * sizeof(aas_reachability_t) +
					aasworld.numportals * sizeof(aas_portal_t) +
					aasworld.numclusters * sizeof(aas_cluster_t);
	botimport.Print(PRT_MESSAGE, "optimized size %d KB\n", optimized >> 10);
} //end of the function AAS_FileInfo
#endif //AASFILEDEBUG
//===========================================================================
static bool AAS_ValidRange(int first, int count, int total)
{
	return count == 0 || (first >= 0 && count > 0 && first <= total - count);
}

static bool AAS_ValidGeometry()
{
	const auto &w = aasworld;
	for (int i = 1; i < w.numedges; ++i)
		for (int vertex : w.edges[i].v)
			if (vertex < 0 || vertex >= w.numvertexes) return false;
	for (int i = 0; i < w.edgeindexsize; ++i)
		if (w.edgeindex[i] <= -w.numedges || w.edgeindex[i] >= w.numedges) return false;
	for (int i = 1; i < w.numfaces; ++i)
	{
		const auto &face = w.faces[i];
		if (!AAS_ValidRange(face.firstedge, face.numedges, w.edgeindexsize) ||
			face.planenum < 0 || face.planenum >= w.numplanes ||
			face.frontarea < 0 || face.frontarea >= w.numareas ||
			face.backarea < 0 || face.backarea >= w.numareas) return false;
	}
	for (int i = 0; i < w.faceindexsize; ++i)
		if (w.faceindex[i] <= -w.numfaces || w.faceindex[i] >= w.numfaces) return false;
	for (int i = 1; i < w.numareas; ++i)
		if (!AAS_ValidRange(w.areas[i].firstface, w.areas[i].numfaces, w.faceindexsize)) return false;
	return true;
}

// Node zero is solid, negative children are areas. The root is node one.
// Retail nodes reference higher-numbered children, which rules out cycles
// in one pass. A deep tree does not imply high trace stack use (Arcane
// Citadel has 246 levels). Check other orderings with an iterative walk.
static bool AAS_ValidTree()
{
	const auto &w = aasworld;
	if (w.numnodes < 2) return false;
	bool ordered = true;
	for (int i = 1; i < w.numnodes; ++i)
	{
		const auto &node = w.nodes[i];
		if (node.planenum < 0 || node.planenum >= w.numplanes) return false;
		for (int child : node.children)
		{
			if (child <= -w.numareas || child >= w.numnodes) return false;
			if (child > 0 && child <= i) ordered = false;
		}
	}
	if (ordered) return true;

	struct Visit { int parent, side; };
	Visit *visited = botlib::ClearedAlloc<Visit>(w.numnodes);
	if (!visited) return false;
	int current = 1;
	visited[current].parent = -1;
	while (current > 0)
	{
		auto &v = visited[current];
		if (v.side == 2)
		{
			v.side = 3; // both branches complete
			current = v.parent;
			continue;
		}
		const int child = w.nodes[current].children[v.side++];
		if (child <= 0 || visited[child].side == 3) continue;
		if (visited[child].parent) break; // back edge to an ancestor
		visited[child].parent = current;
		current = child;
	}
	FreeMemory(visited);
	return current == -1;
}

static bool AAS_ValidRouting()
{
	const auto &w = aasworld;
	// Area zero is solid. The routing tables never assign it any links.
	if (w.areasettings[0].numreachableareas != 0) return false;
	// The allocator takes a signed byte count. Each link reserves a list
	// of crossed areas and one travel time per exit from its destination.
	if (w.reachabilitysize > INT_MAX / static_cast<int>(sizeof(int) * MAX_REACHABILITYPASSAREAS))
		return false;
	uint64_t bytes = w.numareas * sizeof(unsigned short **);
	int mostExits = 0;
	// The reversed-link pool has one slot per reachability. Validate the
	// sum too, since individually bounded ranges could still overlap.
	int remaining = w.reachabilitysize;
	for (int i = 1; i < w.numareas; ++i)
	{
		const auto &s = w.areasettings[i];
		if (!AAS_ValidRange(s.firstreachablearea, s.numreachableareas, w.reachabilitysize) ||
			s.numreachableareas > remaining) return false;
		remaining -= s.numreachableareas;
		if (s.numreachableareas > mostExits) mostExits = s.numreachableareas;
		if (!w.numclusters) continue; // clustering can be built at map startup
		if (s.cluster < 0)
		{
			if (s.cluster <= -w.numportals || w.portals[-s.cluster].areanum != i) return false;
		}
		else if (s.cluster > 0)
		{
			if (s.cluster >= w.numclusters || s.clusterareanum < 0 ||
				s.clusterareanum >= w.clusters[s.cluster].numareas) return false;
		}
		else if (s.numreachableareas) return false;
	}
	for (int i = 0; i < w.reachabilitysize; ++i)
		if (w.reachability[i].areanum < 0 || w.reachability[i].areanum >= w.numareas) return false;

	// AAS_CalculateAreaTravelTimes pads each row to a multiple of sizeof(long).
	// Only unusually large graphs require counting the actual pairs of links.
	const uint64_t links = w.reachabilitysize - remaining;
	bytes += links * (sizeof(unsigned short *) + (sizeof(long) - 1) * sizeof(unsigned short));
	if (bytes + links * mostExits * sizeof(unsigned short) >= INT_MAX)
	{
		for (int i = 1; i < w.numareas; ++i)
		{
			const auto &s = w.areasettings[i];
			for (int j = 0; j < s.numreachableareas; ++j)
			{
				const int target = w.reachability[s.firstreachablearea + j].areanum;
				bytes += w.areasettings[target].numreachableareas * sizeof(unsigned short);
				if (bytes >= INT_MAX) return false;
			}
		}
	}

	if (!w.numclusters) return true;
	// A portal belongs to two clusters. All other areas belong to at most one.
	int slots = w.numareas + w.numportals;
	for (int i = 0; i < w.numclusters; ++i)
	{
		const auto &c = w.clusters[i];
		if (c.numareas < 0 || c.numareas > slots || c.numreachabilityareas < 0 ||
			c.numreachabilityareas > c.numareas ||
			!AAS_ValidRange(c.firstportal, c.numportals, w.portalindexsize)) return false;
		slots -= c.numareas;
		for (int j = 0; j < c.numportals; ++j)
		{
			const int index = w.portalindex[c.firstportal + j];
			if (index <= 0 || index >= w.numportals) return false;
			const auto &portal = w.portals[index];
			if (portal.frontcluster != i && portal.backcluster != i) return false;
		}
	}
	for (int i = 0; i < w.numportals; ++i)
	{
		const auto &p = w.portals[i];
		if (p.areanum < 0 || p.areanum >= w.numareas) return false;
		if (!i) continue;
		if (w.areasettings[p.areanum].cluster != -i ||
			p.frontcluster <= 0 || p.frontcluster >= w.numclusters ||
			p.backcluster <= 0 || p.backcluster >= w.numclusters ||
			p.clusterareanum[0] < 0 || p.clusterareanum[0] >= w.clusters[p.frontcluster].numareas ||
			p.clusterareanum[1] < 0 || p.clusterareanum[1] >= w.clusters[p.backcluster].numareas) return false;
	}
	return true;
}

// Quake Live uses the version 5 directory encoding starting at byte 8.
// Version 4 has the same layout with a plain checksum and directory.
static void AAS_TransformHeader(aas_header_t &header)
{
	auto *data = reinterpret_cast<byte *>(&header) + 8;
	for (size_t i = 0; i < sizeof(header) - 8; ++i)
		data[i] ^= static_cast<byte>(i * 119);
}

static int AAS_ReadFile(const char *filename, fileHandle_t fp, int fileSize)
{
	aas_header_t header = {};
	constexpr int headerSize = sizeof(header);
	if (fileSize < headerSize || botimport.FS_Read(&header, headerSize, fp) != headerSize)
	{
		AAS_Error("short AAS header in %s\n", filename);
		return BLERR_CANNOTREADAASLUMP;
	}
	if (LittleLong(header.ident) != AASID)
	{
		AAS_Error("%s is not an AAS file\n", filename);
		return BLERR_WRONGAASFILEID;
	}
	const int version = LittleLong(header.version);
	if (version == AASVERSION) AAS_TransformHeader(header);
	else if (version != AASVERSION_OLD)
	{
		AAS_Error("aas file %s is version %i, not %i\n", filename, version, AASVERSION);
		return BLERR_WRONGAASFILEVERSION;
	}
	aasworld.bspchecksum = atoi(LibVarGetString("sv_mapChecksum"));
	if (LittleLong(header.bspchecksum) != aasworld.bspchecksum)
	{
		AAS_Error("aas file %s is out of date\n", filename);
		return BLERR_WRONGAASFILEVERSION;
	}

	// Check the complete directory before committing any map-lifetime hunk
	// memory. Optimized retail maps have several empty geometry lumps.
	if (!AAS_VisitLumps([&](int id, auto *data, int &count) {
		auto &lump = header.lumps[id];
		const int offset = lump.fileofs = LittleLong(lump.fileofs);
		const int length = lump.filelen = LittleLong(lump.filelen);
		constexpr int stride = sizeof(*data);
		if (length < 0 || length % stride ||
			(length && (offset < headerSize || offset > fileSize - length)))
		{
			AAS_Error("invalid lump %d in %s (offset %d, length %d)\n", id, filename, offset, length);
			return false;
		}
		count = length / stride;
		return true;
	})) return BLERR_CANNOTREADAASLUMP;

	if (aasworld.numareas < 2 || aasworld.numareas != aasworld.numareasettings ||
		aasworld.numnodes < 2 || !aasworld.numplanes)
	{
		AAS_Error("incomplete AAS area or node tables in %s\n", filename);
		return BLERR_CANNOTREADAASLUMP;
	}

	int position = headerSize;
	if (!AAS_VisitLumps([&](int id, auto *&data, int count) {
		const auto &lump = header.lumps[id];
		if (count && position != lump.fileofs)
		{
			// Loose files return fseek's zero, PK3 files return the offset.
			const int result = botimport.FS_Seek(fp, lump.fileofs, FS_SEEK_SET);
			if (result != 0 && result != lump.fileofs)
			{
				AAS_Error("can't seek to lump %d in %s\n", id, filename);
				return false;
			}
		}
		using Element = std::remove_reference_t<decltype(*data)>;
		data = count ? botlib::HunkAlloc<Element>(count) : botlib::ClearedHunkAlloc<Element>();
		if (!data || (count && botimport.FS_Read(data, lump.filelen, fp) != lump.filelen))
		{
			AAS_Error("can't read lump %d in %s\n", id, filename);
			return false;
		}
		if (count) position = lump.fileofs + lump.filelen;
		return true;
	})) return BLERR_CANNOTREADAASLUMP;

	AAS_SwapAASData();
	const char *problem = !AAS_ValidGeometry() ? "geometry" :
		!AAS_ValidTree() ? "node tree" : !AAS_ValidRouting() ? "routing tables" : nullptr;
	if (problem)
	{
		AAS_Error("invalid AAS %s in %s\n", problem, filename);
		return BLERR_CANNOTREADAASLUMP;
	}
	return BLERR_NOERROR;
}

int AAS_LoadAASFile(const char *filename)
{
	botimport.Print(PRT_MESSAGE, "trying to load %s\n", filename);
	AAS_DumpAASData();
	fileHandle_t fp = 0;
	const int fileSize = botimport.FS_FOpenFile(filename, &fp, FS_READ);
	if (!fp)
	{
		AAS_Error("can't open %s\n", filename);
		return BLERR_CANNOTOPENAASFILE;
	}
	const int result = AAS_ReadFile(filename, fp, fileSize);
	botimport.FS_FCloseFile(fp);
	if (result != BLERR_NOERROR)
	{
		AAS_DumpAASData();
		return result;
	}
	aasworld.loaded = qtrue;
#ifdef AASFILEDEBUG
	AAS_FileInfo();
#endif
	return BLERR_NOERROR;
}

qboolean AAS_WriteAASFile(const char *filename)
{
	botimport.Print(PRT_MESSAGE, "writing %s\n", filename);
	aas_header_t header = {};
	header.ident = LittleLong(AASID);
	header.version = LittleLong(AASVERSION);
	header.bspchecksum = LittleLong(aasworld.bspchecksum);

	// Compute the whole directory up front so a write never needs to seek.
	int position = sizeof(header);
	if (!AAS_VisitLumps([&](int id, const auto *data, int count) {
		constexpr int stride = sizeof(*data);
		if (count < 0 || (count && !data) || count > (INT_MAX - position) / stride) return false;
		const int bytes = count * stride;
		header.lumps[id] = {LittleLong(position), LittleLong(bytes)};
		position += bytes;
		return true;
	})) return qfalse;
	AAS_TransformHeader(header);

	fileHandle_t fp = 0;
	botimport.FS_FOpenFile(filename, &fp, FS_WRITE);
	if (!fp)
	{
		botimport.Print(PRT_ERROR, "error opening %s\n", filename);
		return qfalse;
	}
	bool ok = botimport.FS_Write(&header, sizeof(header), fp) == sizeof(header);
	if (ok)
	{
		AAS_SwapAASData();
		ok = AAS_VisitLumps([&](int, const auto *data, int count) {
			const int bytes = count * static_cast<int>(sizeof(*data));
			return !bytes || botimport.FS_Write(data, bytes, fp) == bytes;
		});
		// Routing continues using the live arrays, including on a short write.
		AAS_SwapAASData();
	}
	botimport.FS_FCloseFile(fp);
	return ok ? qtrue : qfalse;
}
