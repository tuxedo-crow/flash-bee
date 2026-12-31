// Twin Bolt | single-piece desk stand for the original soldered Flash Bee.
// Requires BOSL2. Units are mm. The bed is Z=0, X=0 bisects the switch,
// Y=0 is 3 mm behind the Bee's lower back corner. Look from -Y.
// Print stand (plain), dark + faces (two jobs), or the assembled XL project.
// For a stand already printed without side supports, print just bolsters.
// The *_preview modes show the assembled colors in F5.
include <BOSL2/std.scad>

part = "xl_preview"; // [xl_preview, faces_preview, dark, faces, fit_test, stand, bolsters, xl_body, xl_bolts]

// The assembled STEP is 20.694 deep, including the black bezel.
bee_depth = 20.7;
bee_width = 51.5;          // 51.477 across the two broad sections in the STEP
// The same case seats on both printers. Size the open cradle and cord
// channel for the larger free fit. Only the Core One+ has peg sockets.
core1_square_free = 0.35;  // per side, inferred from Core One+ PETG gauges
xl_square_free = 0.10;     // per side, measured on the Prusa XL
case_margin = 0.30;        // extra per side for case assembly and tilted faces
side_margin = 0.10;        // extra per side on the straight case flats
lean = 22;                 // degrees back from vertical

/* [Hidden] */
$fn = $preview ? 32 : 64;
eps = 0.01;
line = 0.45;
layer = 0.20;
free_gap = max(core1_square_free,xl_square_free);
throat = bee_depth + 2*(free_gap + case_margin);
lift = 14;                 // Z of the back datum at the bottom of the Bee
back_y = -3;
deck_h = 5.6;
root_z = 4;                // legs overlap the deck below its top bevel
slot_x = 27*line;          // half width of the finger opening in the deck
seat_x = 30*line;          // inner edge of each sloped seat
seat_outer = 56*line;
side_clear = free_gap + side_margin;
side_x = bee_width/2 + side_clear;
side_t = 8*line;
side_top = 71.2;
lead = 1.6;                // flare each inside edge for insertion
lead_h = 2.4;
guard_t = 6*line;          // minimum retaining lip behind the raised bolt
bolt_t = 14*line;
fin_x = 22*line;
fin_w = 22*line;
fin_leg = 12*line;
fin_top = 60;
fin_heel = 36.5;
fin_apex = 47;             // apex of the triangular window
guide_y = 43.2;
guide_h = 10.8;
guide_floor = 6;
cord_d = 6;
cord_margin = 0.25;        // extra per side for a soft jacket
guide_half = cord_d/2 + free_gap + cord_margin;

// In Flash Bee/Flash+Bee_.step the bottom is +Z and the glass faces +Y.
// Rotate 180 about X, then translate [0.08291,-15.210934,58.905365].
// Each lower flank runs from (14.61155,2.98895) to (23.99134,11.11811)
// in (abs(X),height). The switch is between the flanks. Seat only the flats.
flank_slope = 0.6549305384/0.7556890828;
function flank(x) = 2.98895 + (x-14.61155)*flank_slope;
// d increases toward the viewer, normal to the flat back. z is world height.
function y_at(d,z) = back_y + (z-lift)*tan(lean) - d/cos(lean);
function on_grid(x,pitch) = abs(x/pitch-round(x/pitch)) < 1e-6;

// Bolt outline in the front elevation. Both elbows land on material below.
// This keeps the long thin tips out of the print's first layers.
bolt_path = [[seat_x,root_z],[18,root_z],[52.65,46.4],[36.45,44.2],
             [56.7,74.8],[38.7,72.4],[19.8,37.6],[30.6,37.6]];
function rise(i,j) = bolt_path[j][1]-bolt_path[i][1];
function run_x(i,j) = abs(bolt_path[j][0]-bolt_path[i][0]);
assert(rise(1,2)>=run_x(1,2) && rise(3,4)>=run_x(3,4));
assert(lean>0 && lean<45 && fin_apex<fin_top);
assert(fin_heel-fin_leg > y_at(0,fin_apex)+fin_leg);
assert(fin_heel-fin_leg-(y_at(0,fin_apex)+fin_leg) < fin_apex-root_z);
assert(y_at(throat+bolt_t,root_z) > -39.6+1.6, "Move the toes forward for this case");
assert(throat > bee_depth && seat_x>11.6 && seat_outer<26);
assert(side_x > seat_outer && side_t-lead >= 4*line && lead <= lead_h);
assert(guide_half>cord_d/2 && guide_h>guide_floor && guide_floor>=deck_h);
for (t=[guard_t,bolt_t,fin_w,fin_leg,seat_outer-seat_x,side_t]) assert(on_grid(t,line));
for (h=[lift,deck_h,root_z,fin_top,fin_apex,guide_h,guide_floor,side_top,lead_h]) assert(on_grid(h,layer));
echo(throat_mm=throat, lean_deg=lean, switch_opening_mm=2*seat_x,
     side_opening_mm=2*side_x, entry_mm=2*(side_x+lead),
     finger_slot_mm=2*slot_x, cable_floor_width_mm=2*guide_half);

module pair() {
    children();
    mirror([1,0,0]) children();
}

module in_seat() {
    translate([0,back_y,lift]) rotate([-lean,0,0]) children();
}

// Local axes are (X, world Z, additional depth toward the viewer).
// The sweep follows the screen, so the gap is constant all the way down.
module inclined_face(d) {
    multmatrix([[1,0,0,0],[0,tan(lean),-1/cos(lean),y_at(d,0)],
                [0,1,0,0],[0,0,0,1]]) children();
}

module deck() {
    half = [[slot_x,-9],[slot_x,-39.6],[29,-39.6],[39.6,-29],
            [39.6,-9.6],[29.7,39],[15.3,54]];
    radii = [6,4,6,7,7,7,7];
    outline = concat(half,[for(p=reverse(half)) [-p.x,p.y]]);
    cutout = [[-1,18],[11,18],[3,4],[12,4],[-9,-18],[-3,-2],[-12,-2]];
    difference() {
        offset_sweep(round_corners(outline,radius=concat(radii,reverse(radii))),
            h=deck_h, bottom=os_chamfer(width=0.6,height=0.8),
            top=os_chamfer(width=1.6,height=1.6),offset="delta",cp=[0,0]);
        translate([0,15,-eps]) linear_extrude(deck_h+2*eps)
            scale([0.78,1]) polygon(round_corners(cutout,radius=0.9));
    }
}

module lightning() {
    inclined_face(throat)
        offset_sweep(round_corners(bolt_path,radius=[0.7,1,1.3,1,1.4,1.4,1,1]),
            h=bolt_t,top=os_chamfer(width=1.5,height=1.65),offset="delta",cp=[0,0]);
}

module return_web() {
    // Grow the return under the lightning elbow into a sloping facet.
    // It also catches the lower corner of the Bee if it tips forward.
    start = 33.8;
    finish = 37.8;
    web_t = bolt_t-2*line;
    assert((web_t-guard_t)/(finish-start)/cos(lean)-tan(lean) <= 1);
    web = [[seat_x,root_z],[16.65,root_z],[35.1,40],
           [22.05,40],[seat_x,29.6]];
    inclined_face(throat)
        intersection() {
            translate([0,0,-eps]) linear_extrude(web_t+eps)
                polygon(round_corners(web,radius=1.35));
            rotate([90,0,90]) linear_extrude(40)
                polygon([[3,-1],[41,-1],[41,web_t],[finish,web_t],
                         [start,guard_t],[3,guard_t]]);
        }
}

// Trim a solid foot to the measured tangent plane. The rounded parts of
// the case turn away from this plane at both ends, leaving a natural lead-in.
module foot() {
    intersection() {
        translate([seat_x,-40,root_z]) cube([seat_outer-seat_x,45,38]);
        inclined_face(-20) linear_extrude(20+throat+eps)
            translate([0,2]) square([30,37]);
        in_seat() translate([0,25,0]) rotate([90,0,0]) linear_extrude(60)
            polygon([[0,-30],[30,-30],[30,flank(30)],[0,flank(0)]]);
    }
}

// The Bee is full width 15–22 and 49–71 mm above its bottom. Catch both
// bands. At the upper band leave only a narrow tongue ahead of the USB plug.
// The flat outside also serves as the print bed for the retrofit pair.
module bolster(retrofit=false) {
    base = retrofit ? deck_h : root_z;
    front = retrofit ? throat-eps : throat+eps;
    heel = throat-30*line;
    tip = throat-14*line;
    lower = 37.6;
    upper = 60;
    pad_base = base+4*layer;  // clear the corner where the old foot meets the deck
    pad_top = 20;
    pad_x = retrofit ? seat_outer : seat_outer-eps;
    assert(heel < tip && tip >= 10.15+5.5, "Leave room behind the tip for USB");
    assert(abs(y_at(tip,upper)-y_at(heel,lower)) <= upper-lower);
    profile = [[y_at(front,base),base],[y_at(heel,base),base],
               [y_at(heel,lower),lower],[y_at(tip,upper),upper],
               [y_at(tip,side_top),side_top],[y_at(front,side_top),side_top]];
    difference() {
        translate([side_x,0,0]) rotate([90,0,90]) linear_extrude(side_t)
            polygon(round_corners(profile,radius=[0,0,6,5,1.6,1.6]));
        // Bevel toward the outside at the mouth. Keep the bearing faces flat.
        translate([side_x,10,side_top]) rotate([90,0,0]) linear_extrude(55)
            polygon([[-eps,-lead_h-eps],[lead+eps,eps],[-eps,eps]]);
    }
    // The step registers against the outer face of the original sloping foot.
    inclined_face(heel+2*line) linear_extrude(throat-heel-4*line)
        translate([pad_x,pad_base]) square([side_x-pad_x+eps,pad_top-pad_base]);
}

module bolsters() {
    // Both pads up, wide ends facing each other. Tip each one up about Y.
    pair() translate([3-deck_h,14,side_x+side_t]) rotate([0,90,0]) bolster(true);
}

module backrest() {
    // Keep the internal apex sharp. A radius here would make a flat roof.
    frame = [[y_at(0,root_z),root_z],[fin_heel,root_z],
             [23.4,fin_top],[y_at(0,fin_top),fin_top]];
    opening = [[y_at(0,root_z)+fin_leg,root_z],[fin_heel-fin_leg,root_z],
               [y_at(0,fin_apex)+fin_leg,fin_apex]];
    translate([fin_x,0,0]) rotate([90,0,90]) difference() {
        offset_sweep(round_corners(frame,radius=[1,1,2.6,1.2]),h=fin_w,
            top=os_chamfer(width=1.2,height=1.2),offset="delta",cp=[0,0]);
        translate([0,0,-eps]) linear_extrude(fin_w+2*eps)
            polygon(round_corners(opening,radius=[1.5,1.5,0]));
    }
}

// Drop the jacket in from above. The plug never needs to pass through a hole.
module cable_guide() {
    mouth = guide_half + 2*line;
    flare = (mouth-guide_half)/(guide_h-guide_floor);
    translate([0,guide_y,0]) difference() {
        translate([0,0,deck_h-layer])
            offset_sweep(rect([29.7,17.1],rounding=3.6),h=guide_h-deck_h+layer,
                top=os_chamfer(width=2.25,height=guide_h-deck_h),offset="delta");
        translate([-20,0,0]) rotate([90,0,90]) linear_extrude(40)
            polygon([[-guide_half,guide_floor],[guide_half,guide_floor],
                     [mouth+flare,guide_h+1],[-mouth-flare,guide_h+1]]);
    }
}

module stand() {
    deck();
    cable_guide();
    pair() {
        lightning();
        return_web();
        foot();
        bolster();
        backrest();
    }
}

// A hand-held gauge for both clearances and the lower contact planes.
// The outside tabs reach the first full-width band. Hold the Bee upright.
module fit_test() {
    wall = 3*line;
    x1 = seat_x+5*line;
    floor = 0.6;
    height = 7.8;
    front_y = -throat-wall;
    bridge = seat_x+line;
    tab_h = 17;
    tab_d = 14*line;
    assert(tab_h-floor > 15 && tab_d > 5 && height > floor+flank(x1));
    half = [[side_x+wall,wall],[side_x+wall,-tab_d],[side_x,-tab_d],[side_x,0],
            [x1,0],[x1,front_y],[seat_x,front_y],[seat_x,0]];
    translate([0,throat/2,0]) difference() {
        linear_extrude(tab_h) polygon(concat(half, [for (p=reverse(half)) [-p.x,p.y]]));
        // Keep the side tabs tall and the crossbar behind the switch low.
        translate([0,wall+eps,0]) rotate([90,0,0]) linear_extrude(throat+2*wall+2*eps)
            polygon([[-side_x,tab_h+1],[-side_x,2.4],[-x1,2.4],[-x1,height],
                     [x1,height],[x1,2.4],[side_x,2.4],[side_x,tab_h+1]]);
        pair() translate([0,0,floor]) rotate([90,0,0]) linear_extrude(throat)
            polygon([[0,flank(0)],[x1+1,flank(x1+1)],[x1+1,height],[0,height]]);
        translate([0,wall+eps,0]) rotate([90,0,0]) linear_extrude(wall+2*eps)
            polygon([[-bridge,height+1],[-bridge,4.8],[-bridge+3,1.8],
                     [bridge-3,1.8],[bridge,4.8],[bridge,height+1]]);
        translate([-x1-1,front_y-eps,7]) cube([2*x1+2,wall+2*eps,height]);
    }
}

// The XL project contains three co-registered volumes in a single object.
// The first layers are all dark. The two whole bolts start on the deck.
module xl_bolt() {
    intersection() {
        lightning();
        translate([0,-50,deck_h]) cube([65,70,80]);
    }
}

module xl_body() {
    deck();
    cable_guide();
    pair() {
        backrest();
        difference() {
            union() {
                foot();
                return_web();
                bolster();
            }
            lightning();
        }
    }
}

// Single-extruder option. Diamond sockets give each blind roof two slopes.
// Front coordinates use true distances along the inclined face, so a flat
// printed yellow plate fits the bolt without scaling in the slicer.
face_h = 1.4;
edge_inset = 3*line;
pin_side = 8*line;
pin_h = 2;
tilt_margin = 0.10;        // additional, unmeasured, per side for the inclined sockets
pin_clear = core1_square_free + tilt_margin;
pin_end_clear = 0.6;
pin_centers = [[31.05,27.2],[41.4,63.2]];  // [X, world Z]
assert(pin_h+pin_end_clear+guard_t <= bolt_t);
assert(on_grid(pin_h,layer) && on_grid(face_h,layer));
assert(cos(lean)*cos(45) <= cos(45)); // downward vertical component of socket roof normals

module face_frame() {
    translate([0,y_at(throat+bolt_t,0),0]) rotate([90-lean,0,0]) children();
}

module pin_locations() {
    for (p=pin_centers) translate([p.x,p.y/cos(lean),0]) rotate(45) children();
}

module sockets() {
    side = pin_side+2*pin_clear;
    depth = pin_h+pin_end_clear;
    face_frame() pin_locations() translate([-side/2,-side/2,-depth])
        cube([side,side,depth+eps]);
}

module dark() {
    difference() {
        stand();
        pair() sockets();
    }
}

module faceplate() {
    toe_z = deck_h+layer;
    // Continue the two straight lower sides to the same height above the deck.
    function toe(a,b) = a.x+(toe_z-a.y)*(b.x-a.x)/(b.y-a.y);
    outline = concat([[toe(bolt_path[0],bolt_path[7]),toe_z],
                      [toe(bolt_path[1],bolt_path[2]),toe_z]],
                     [for (i=[2:7]) bolt_path[i]]);
    flat = [for(p=outline) [p.x,p.y/cos(lean)]];
    linear_extrude(face_h) polygon(round_corners(offset(flat,delta=-edge_inset),
                                                radius=[0.7,0.7,0.9,2.2,1,1,0.9,2.2]));
    pin_locations() translate([0,0,face_h-eps])
        offset_sweep(rect(pin_side),h=pin_h+eps,top=os_chamfer(height=0.4,width=0.45),
                     offset="delta");
}

module faces() {
    // Visible sides on the bed. Studs face up.
    pair() translate([-12,-43,0]) faceplate();
}

module installed_face() {
    // The two printed pieces trade sides when turned face out.
    face_frame() translate([0,0,face_h]) mirror([0,0,1]) faceplate();
}

if (part=="stand") stand();
else if (part=="bolsters") bolsters();
else if (part=="fit_test") fit_test();
else if (part=="dark") dark();
else if (part=="faces") faces();
else if (part=="xl_body") xl_body();
else if (part=="xl_bolts") pair() xl_bolt();
else if (part=="xl_preview") {
    // Resolve the two CSG trees before OpenCSG draws their shared boundary.
    color("#222B39") render(convexity=8) xl_body();
    color("#FFCE00") render(convexity=8) pair() xl_bolt();
} else if (part=="faces_preview") {
    color("#222B39") dark();
    color("#FFCE00") pair() installed_face();
} else assert(false,"Unknown part");
