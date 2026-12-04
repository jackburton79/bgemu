#ifndef __PATHFIND_H
#define __PATHFIND_H

#include "IETypes.h"

#include <climits>
#include <deque>


typedef bool(*test_function)(const IE::point& start);
typedef void(*debug_function)(const IE::point& pt);
typedef std::deque<IE::point> PointList;


class PathNotFoundException : public std::runtime_error {
public:
	PathNotFoundException();
};

struct PathFindStats {
	// pathfind algo
	uint32 generated_nodes = 0;
	uint32 expanded_nodes = 0;
	uint32 updated_nodes = 0;
	uint32 max_open_nodes = 0;

	// path
	uint32 path_nodes;
	uint32 path_length;

	void Dump() const;
	void Reset();
};


class Path {
public:
	Path();
	Path(const IE::point start, const IE::point end, test_function func);
	~Path();

	void Set(const IE::point& start, const IE::point& end, test_function func);
	void Clear();

	IE::point Start() const;
	IE::point End() const;

	void AddPoint(const IE::point& point, test_function func);

	IE::point NextStep(int step = 1);
	bool IsEmpty() const;
	bool IsEnd() const;
	void Rewind();

	const PathFindStats& Statistics() const { return fStats; };

private:
	PointList fPoints;
	PointList::iterator fIterator;

	PathFindStats fStats = {};
};


struct SearchNode;
namespace jgame { class Bitmap; }

using namespace jgame;

class NodeSearchContext;
class PathFinder {
public:
	const static int kStep = 5;

	PathFinder(int16 step = kStep, test_function func = IsPassableDefault, bool checkNeighbors = false);
	~PathFinder();

	static void SetDebug(debug_function callback);

	PointList GeneratePath(const IE::point& start, const IE::point& end);

	bool HasLineOfSight(const IE::point &from, const IE::point& to) const;

	static bool IsPassableDefault(const IE::point& start) { return true; };

	const PathFindStats& Statistics() const;

private:
	int16 fStep;
	test_function fTestFunction;
	bool fCheckNeighbors;
	mutable PathFindStats fStats = {};

	static debug_function sDebugFunction;

	IE::point HalfPoint(const IE::point& start, const IE::point& end);

	bool IsCloseEnough(const IE::point& point, const IE::point& goal) const;
	uint32 MovementCost(const IE::point& pointA, const IE::point& pointB) const;

	SearchNode* _InitializeSearch(NodeSearchContext& context, IE::point start, IE::point end);
	PointList _BuildPath(SearchNode* goalNode);

	bool _IsPassable(const IE::point& point) const;
	bool _IsReachable(const IE::point& current, const IE::point& point) const;
	void _AddIfPassable(const IE::point& point,
			const SearchNode& current,
			const IE::point& goal,
			NodeSearchContext* nodeList);
	void _UpdateNodeCost(SearchNode* node, const SearchNode& current,
			const IE::point& goal, NodeSearchContext& closedNodeList ) const;
	bool _WalkLine(const IE::point& from, const IE::point& to, PointList* outPoints) const;
	void _GetSmoothenPath(PointList& pointList);
};


#endif // __PATHFIND_H
