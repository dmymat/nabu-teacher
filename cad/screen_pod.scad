// Корпус екрана 1.3" і датчика AJ-SR04M на кришку Набу. Розміри в мм.
// Вигляд спереду: x вправо, y вглиб, z вгору від кришки.
part = "pod";   // pod | drill | test | asm | clash
$fn = 64;

// --- корпус ---
W = 86; D = 74; H = 48;
wall = 2.8; front = 3.6; top = 3;
tilt = 28;                  // нахил передньої стінки від вертикалі
// --- екран (ПЕРЕВІРИТИ штангенциркулем) ---
oled = [35.4, 33.5];        // плата
oled_holes = [30.4, 28.5];  // між центрами отворів
oled_x = 55.5; oled_s = 28;   // центр: зліва / вгору по схилу
glass = [34.8, 23.6];       // скло з запасом
window = [31.5, 17];        // вікно
window_dy = 0;              // зсув вікна вгору відносно центру плати
oled_post = 2; m3_pilot = 2.6; oled_pilot = 4.8;
// --- датчик ---
probe_d = 22.3;             // 22 + запас на усадку
probe_x = 23.5; probe_s = 28;
// --- плата датчика (ПЕРЕВІРИТИ) ---
brd = [41, 28]; brd_holes = [36, 23.5];
brd_c = [32, 55.5];        // центр x, y
brd_gap = 14; m2_pilot = 1.7;
// --- кріплення до кришки ---
screws = [[7.2, 27], [W-7.2, 27], [7.2, D-6.4], [W-7.2, D-6.4]];
boss_h = 13; boss_d = 8.4; m3_depth = 11;
cable = [48, 44]; cable_d = 14;

function face_y(z) = z*tan(tilt);
module on_face(x, s) translate([x, 0, 0]) rotate([-tilt, 0, 0]) translate([0, 0, s]) rotate([-90, 0, 0]) children();
// у on_face: x вправо, y ВНИЗ по схилу, z всередину корпусу

module outer() rotate([90,0,90]) linear_extrude(W)
  polygon([[0,0],[D,0],[D,H],[face_y(H),H]]);
module inner() translate([wall,0,0]) rotate([90,0,90]) linear_extrude(W-2*wall) {
  f = front/cos(tilt);
  polygon([[f-face_y(1),-1],[D-wall,-1],[D-wall,H-top],[f+face_y(H-top),H-top]]);
}
module quad(p) for (i=[-1,1], j=[-1,1]) translate([i*p[0]/2, j*p[1]/2, 0]) children();

module oled_posts(base) difference() {
  quad(oled_holes) translate([0,0,base-0.1]) cylinder(d=6.4, h=oled_post+0.1);
  translate([-glass[0]/2, -glass[1]/2, base]) cube([glass[0], glass[1], 10]);
}
module face_cuts(t) {
  // вікно з фаскою назовні
  translate([0,-window_dy,0]) hull() {
    translate([-window[0]/2,-window[1]/2,t]) cube([window[0],window[1],0.1]);
    translate([-window[0]/2,-window[1]/2,1.6]) cube([window[0],window[1],0.1]);
    translate([-window[0]/2-1.8,-window[1]/2-1.8,-0.2]) cube([window[0]+3.6,window[1]+3.6,0.1]);
  }
  translate([0,-window_dy,t]) translate([-window[0]/2,-window[1]/2,-0.1]) cube([window[0],window[1],1]);
  quad(oled_holes) translate([0,0,t+oled_post-oled_pilot]) cylinder(d=m3_pilot, h=10);
}
module boss(p) {
  left = p[0] < W/2; wx = left ? 1 : W-2;
  hull() {
    translate([p[0],p[1],0]) cylinder(d=boss_d, h=boss_h);
    translate([wx, p[1]-boss_d/2, 0]) cube([1, boss_d, boss_h]);
    translate([wx, p[1]-boss_d/2, 0]) cube([1, boss_d, boss_h + 11]);  // скіс: друк без підпор
  }
}
module pod() difference() {
  union() {
    difference() { outer(); inner(); }
    intersection() { outer(); union() {
      for (p=screws) boss(p);
      on_face(oled_x, oled_s) oled_posts(front);
      translate([brd_c[0],brd_c[1],H-top-brd_gap]) quad(brd_holes) { cylinder(d=5, h=brd_gap+0.1); translate([0,0,brd_gap-2]) cylinder(d1=5,d2=8,h=2.1);}
    } }
  }
  on_face(oled_x, oled_s) face_cuts(front);
  on_face(probe_x, probe_s) translate([0,0,-1]) cylinder(d=probe_d, h=front+4);
  for (p=screws) translate([p[0],p[1],-0.1]) { cylinder(d=m3_pilot, h=m3_depth); cylinder(d1=3.6,d2=m3_pilot,h=0.7); }
  translate([brd_c[0],brd_c[1],H-top-brd_gap-0.1]) quad(brd_holes) cylinder(d=m2_pilot, h=10);
}
// шаблон для свердління: класти зверху на кришку, паз = перед
module drill() difference() {
  cube([W, D, 1.2]);
  for (p=screws) translate([p[0],p[1],-1]) cylinder(d=3.4, h=4);
  translate([cable[0],cable[1],-1]) cylinder(d=cable_d, h=4);
  translate([W/2,0,-1]) cylinder(d=8, h=4, $fn=3);
  translate([16,30,-1]) cube([20,28,4]); translate([60,30,-1]) cube([10,28,4]);
}
// швидка проба посадки: екран, датчик, плата
module test() {
  difference() {
    union() { translate([-49,-20,0]) cube([69,40,front]); oled_posts(front); }
    face_cuts(front);
    translate([probe_x-oled_x,0,-1]) cylinder(d=probe_d, h=9);
  }
  translate([0,42,0]) difference() {
    union() { translate([-21,-15,0]) cube([42,30,1.6]); quad(brd_holes) cylinder(d=5,h=6); }
    quad(brd_holes) translate([0,0,1]) cylinder(d=m2_pilot,h=9);
    translate([-14,-8,-1]) cube([28,16,5]);
  }
}
// макети деталей
module d_oled() on_face(oled_x, oled_s) {
  color("navy") translate([-oled[0]/2,-oled[1]/2,front+oled_post+0.02]) difference(){cube([oled[0],oled[1],1.6]); translate([oled[0]/2,oled[1]/2,-1]) quad(oled_holes) cylinder(d=3,h=5);}
  color("black") translate([-17.2,-11.6,front+oled_post-1.6]) cube([34.4,23.2,1.6]);
  color("gray") translate([-14,-14,front+oled_post+1.7]) cube([28,28,2.4]);
}
module d_probe() color("dimgray") on_face(probe_x, probe_s) { translate([0,0,-2]) cylinder(d=25,h=1.98); translate([0,0,-1]) cylinder(d=22,h=20); translate([0,0,19]) cylinder(d=6,h=5);}
module d_board() translate([brd_c[0],brd_c[1],H-top-brd_gap]) {
  color("blue") translate([-brd[0]/2,-brd[1]/2,-1.62]) difference(){cube([brd[0],brd[1],1.6]); translate([brd[0]/2,brd[1]/2,-1]) quad(brd_holes) cylinder(d=2.8,h=5);}
  color("gold") translate([-14,-9,0]) cube([28,18,11]);
  color("white") translate([-5,-4,-14]) cube([10,8,12.3]);            // роз'єм зі штекером
  color("black") translate([-5,-brd[1]/2-17,0.3]) cube([10.2,17,2.6]); // Dupont уперед
}
module dummies() { d_oled(); d_probe(); d_board(); }
if (part=="pod") pod();
if (part=="drill") drill();
if (part=="test") test();
if (part=="asm") { %pod(); dummies(); }
if (part=="cut") { difference(){pod(); translate([-1,-1,-1]) cube([6,200,200]);} dummies(); }
if (part=="clash") intersection() { pod(); dummies(); }
if (part=="clash2") { intersection(){d_oled();d_board();} intersection(){d_probe();d_board();} intersection(){d_oled();d_probe();} }
if (part=="lid") intersection() { dummies(); translate([-50,-50,-100]) cube([200,200,100]); }
if (part=="tools") intersection() { pod(); union() {
  translate([brd_c[0],brd_c[1],-5]) quad(brd_holes) cylinder(d=4, h=H-top-brd_gap+3);
  on_face(oled_x,oled_s) for(i=[-1,1]) translate([i*oled_holes[0]/2,oled_holes[1]/2,front+oled_post+1.7]) cylinder(d=6,h=30);
  on_face(oled_x,oled_s) for(i=[-1,1]) translate([i*oled_holes[0]/2,-oled_holes[1]/2,front+oled_post+1.7]) rotate([-9,0,0]) cylinder(d=5,h=62);
} }
