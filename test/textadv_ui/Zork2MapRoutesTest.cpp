#include "activities/games/textadv/Zork2MapRoutes.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace textadv_ui::zork2routes;
using textadv_ui::zork2shape::Shape;

static void directionMatches(Point from,Point to,Point expected) {
  const int dx=to.x-from.x,dy=to.y-from.y;
  assert(dx*expected.y-dy*expected.x==0);
  assert(dx*expected.x+dy*expected.y>0);
}
static double distanceToOutline(Point p,const Room& room) {
  const auto polygon=outline(room);double best=1e30;
  for(size_t i=0;i<polygon.size();++i){
    const auto a=polygon[i],b=polygon[(i+1)%polygon.size()];
    const double dx=b.x-a.x,dy=b.y-a.y,length=dx*dx+dy*dy;
    if(length<1e-9)continue;
    const double t=std::clamp(((p.x-a.x)*dx+(p.y-a.y)*dy)/length,0.0,1.0);
    best=std::min(best,std::hypot(p.x-a.x-t*dx,p.y-a.y-t*dy));
  }
  return best;
}
static void assertClear(const std::vector<Point>& line,const std::vector<Room>& rooms,int clearance=0) {
  assert(!line.empty());
  for(size_t i=1;i<line.size();++i)for(const auto& room:rooms)
    assert(!crossesInterior(line[i-1],line[i],room,clearance));
}
int main() {
  // WEST must stay horizontal, despite the destination's schematic SW position.
  const Room a{1,220,100,100,100,Shape::Rectangle},b{2,20,280,100,100,Shape::Rectangle};
  const auto west=route(a,b,2,3);
  assert(west.departure.border.x==a.x && west.departure.border.y==a.y+a.h/2);
  assert(west.arrival.border.x==b.x+b.w-1 && west.arrival.border.y==b.y+b.h/2);
  directionMatches(west.departure.border,west.departure.lead,directionVector(2));
  directionMatches(west.arrival.lead,west.arrival.border,directionVector(opposite(3)));
  assert(west.arrivalKnown);
  assertClear(connector(west,{a,b}),{a,b});

  // The actual reverse exit can differ from the conventional opposite command.
  const auto asymmetric=route(a,b,2,0);
  assert(asymmetric.arrival.direction==0 && asymmetric.arrival.border.y==b.y);
  assertClear(connector(asymmetric,{a,b}),{a,b});
  directionMatches(asymmetric.arrival.lead,asymmetric.arrival.border,directionVector(1));
  const auto unknown=route(a,b,2);
  assert(!unknown.arrivalKnown && unknown.arrival.direction==-1);

  // Every command bearing intersects the ACTUAL room contour, not its rectangle.
  for(auto shape:{Shape::Rectangle,Shape::Round,Shape::Angled}){
    const Room room{1,50,70,100,100,shape};const Point center{100,120};
    for(int d=0;d<12;++d){
      const auto p=port(room,d);
      Point origin=center;
      if(d==8 || d==9)origin.x+=room.w/5;
      if(d==10 || d==11)origin.y+=room.h/5;
      directionMatches(origin,p.border,directionVector(d));
      directionMatches(p.border,p.lead,directionVector(d));
      assert(distanceToOutline(p.border,room)<=1.1);
    }
    assert(port(room,-1).border==center);
    assert(port(room,8).border.x!=port(room,0).border.x);
    assert(port(room,9).border.x!=port(room,1).border.x);
    assert(port(room,10).border.y!=port(room,3).border.y);
    assert(port(room,11).border.y!=port(room,2).border.y);
  }
  const auto roundDiagonal=port({1,0,0,100,100,Shape::Round},4);
  assert(roundDiagonal.border.x<99 && roundDiagonal.border.y>0);
  const auto angledWest=port({1,0,0,100,100,Shape::Angled},2);
  assert(angledWest.border.x>0 && angledWest.border.y==50);

  // Middle connectors may bend, but must not cut through a third room.
  const Room left{1,0,0,80,80,Shape::Rectangle},right{2,240,0,80,80,Shape::Rectangle};
  for(auto shape:{Shape::Rectangle,Shape::Round,Shape::Angled}){
    const Room blocker{3,120,0,80,80,shape};const std::vector<Room> rooms{left,right,blocker};
    const auto r=route(left,right,3,2);const auto line=connector(r,rooms);
    assert(line.front()==r.departure.lead && line.back()==r.arrival.lead);
    assert(line.size()>2);assertClear(line,rooms);
  }

  assert(!crossesInterior({0,0},{99,0},{1,0,0,100,100,Shape::Rectangle}));
  assert(crossesInterior({0,10},{99,10},{1,0,0,100,100,Shape::Rectangle}));
  assert(!crossesInterior({0,0},{10,0},{1,0,0,100,100,Shape::Round}));
  const Room enclosing{9,80,-100,180,280,Shape::Rectangle};
  assert(connector(route(left,right,3,2),{left,right,enclosing}).empty());

  // A middle line tangent to a third room's real frame looks like a false
  // doorway. Safety contours must force a detour, including room corners.
  for(auto shape:{Shape::Rectangle,Shape::Round,Shape::Angled}){
    const Room tangentRoom{3,120,40,80,80,shape};
    const std::vector<Room> rooms{left,right,tangentRoom};
    const auto r=route(left,right,3,2);
    assert(!crossesInterior(r.departure.lead,r.arrival.lead,tangentRoom));
    assert(crossesInterior(r.departure.lead,r.arrival.lead,tangentRoom,6));
    const auto path=connector(r,rooms,6);
    assert(path.size()>2);assertClear(path,rooms,6);
    for(size_t i=1;i<path.size();++i){
      const auto ladder=ladderSegments(path[i-1],path[i]);
      for(size_t rung=1;rung<ladder.size();++rung)
        for(const auto& room:rooms)
          assert(!crossesInterior(ladder[rung].a,ladder[rung].b,room,1));
    }
  }

  // Two independent links may not share a long corridor. Endpoint positions
  // remain authoritative; only the middle is moved onto a separate lane.
  for(bool upright:{false,true}){
    Route parallel;
    parallel.departure.lead=upright?Point{50,0}:Point{0,50};
    parallel.arrival.lead=upright?Point{50,240}:Point{240,50};
    const std::vector<Segment> used{{parallel.departure.lead,parallel.arrival.lead}};
    const auto path=connector(parallel,{},6,used);
    assert(path.size()>=4);
    assert(path.front()==parallel.departure.lead && path.back()==parallel.arrival.lead);
    bool separateLane=false;
    for(size_t i=1;i<path.size();++i){
      const auto p=path[i-1],q=path[i];
      if(upright && p.x==q.x && std::abs(p.y-q.y)>100){
        assert(std::abs(p.x-50)>=12);separateLane=true;
      }
      if(!upright && p.y==q.y && std::abs(p.x-q.x)>100){
        assert(std::abs(p.y-50)>=12);separateLane=true;
      }
    }
    assert(separateLane);
  }
  // An actual obstacle detour must also pick another side/lane when the first
  // safe path has already been allocated to an independent connection.
  {
    const Room blocker{3,120,0,80,80,Shape::Rectangle};
    const std::vector<Room> rooms{left,right,blocker};
    const auto r=route(left,right,3,2);
    const auto first=connector(r,rooms);
    std::vector<Segment> occupied;
    for(size_t i=1;i<first.size();++i)occupied.push_back({first[i-1],first[i]});
    const auto second=connector(r,rooms,6,occupied);
    assertClear(second,rooms,6);
    assert(second!=first);
  }

  // T-junctions also obscure ownership: a horizontal stroke must not run
  // through the endpoint of an unrelated vertical section (and vice versa).
  for(bool swap:{false,true}){
    Route junction;
    junction.departure.lead=swap?Point{120,-50}:Point{0,50};
    junction.arrival.lead=swap?Point{120,150}:Point{240,50};
    const std::vector<Segment> occupied=swap
      ?std::vector<Segment>{{{0,50},{120,50}}}
      :std::vector<Segment>{{{120,50},{120,150}}};
    const auto path=connector(junction,{},6,occupied);
    assert(path.size()>2);
    assert(path.front()==junction.departure.lead && path.back()==junction.arrival.lead);
  }

  // Explicit stairs: same vertical departure/arrival ports, plus perpendicular rungs.
  const auto stairs=route(a,b,8,9);
  assert(stairs.staircase && stairs.departure.border.y==a.y && stairs.arrival.border.y==b.y+b.h-1);
  for(auto pair:{Segment{{10,20},{90,20}},Segment{{20,90},{20,10}},Segment{{10,10},{90,90}}}){
    const auto segments=ladderSegments(pair.a,pair.b);
    assert(segments.size()>3 && segments[0].a==pair.a && segments[0].b==pair.b);
    const Point axis{pair.b.x-pair.a.x,pair.b.y-pair.a.y};
    for(size_t i=1;i<segments.size();++i){
      const Point rung{segments[i].b.x-segments[i].a.x,segments[i].b.y-segments[i].a.y};
      assert(axis.x*rung.x+axis.y*rung.y==0);
      assert(std::hypot(double(rung.x),double(rung.y))>=7);
    }
  }
  assert(ladderSegments({0,0},{0,0}).empty());
  assert(!route(a,b,2,3).staircase);
  for(int d=0;d<12;++d)assert(opposite(opposite(d))==d);
  std::cout<<"Exact compass ports, true contour intersections, asymmetric/unknown arrivals, obstacle detours and stairs passed\n";
}
