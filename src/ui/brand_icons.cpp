#include "brand_icons.hpp"
#include "../library/brand_paths.hpp"

#include <wrl/client.h>

#include <cctype>
#include <cmath>

namespace brand_icons {
namespace {

// Simple Icons (CC0): steam, gogdotcom, epicgames, battledotnet, ea, ubisoft, playstation, commodore, retroarch;
// wii and wiiu are the two halves of its former wiiu logo (simple-icons 5.24), each framed on its own; gamecube is
// Wikimedia Commons' GC_Logo.svg, its three faces filled with one colour.
constexpr Icon icons[] = {
    // Gacha: a kitsune mask with pointed ears, a diamond and cut-out eyes.
    {"gacha", "M2 1Q6 2 9 6Q12 5 15 6Q18 2 22 1Q23 6 21 11L23 14L19 15L21 16Q17 18 15 21Q12 24 9 21Q7 18 3 16L5 15L1 14L3 11Q1 6 2 1Z"
              "M4 4L7 7L4 9ZM20 4L17 7L20 9ZM12 7L13.5 9L12 11L10.5 9Z"
              "M5 11Q9 11 11 15Q6 15 5 11ZM19 11Q15 11 13 15Q18 15 19 11ZM10 18Q12 17 14 18L12 20Z", true},
    {"steam", brand_paths::steam},
    {"gog", brand_paths::gog},
    {"epic", brand_paths::epic},
    {"battlenet", brand_paths::battlenet},
    {"ea", brand_paths::ea},
    {"ubisoft", brand_paths::ubisoft},
    {"playstation", "M8.984 2.596v17.547l3.915 1.261V6.688c0-.69.304-1.151.794-.991.636.18.76.814.76 1.505v5.875c2.441 1.193 4.362-.002 4.362-3.152 0-3.237-1.126-4.675-4.438-5.827-1.307-.448-3.728-1.186-5.39-1.502zm4.656 16.241l6.296-2.275c.715-.258.826-.625.246-.818-.586-.192-1.637-.139-2.357.123l-4.205 1.5V14.98l.24-.085s1.201-.42 2.913-.615c1.696-.18 3.785.03 5.437.661 1.848.601 2.04 1.472 1.576 2.072-.465.6-1.622 1.036-1.622 1.036l-8.544 3.107V18.86zM1.807 18.6c-1.9-.545-2.214-1.668-1.352-2.32.801-.586 2.16-1.052 2.16-1.052l5.615-2.013v2.313L4.205 17c-.705.271-.825.632-.239.826.586.195 1.637.15 2.343-.12L8.247 17v2.074c-.12.03-.256.044-.39.073-1.939.331-3.996.196-6.038-.479z"},
    {"commodore", "M11.202.798C5.016.798 0 5.814 0 12s5.016 11.202 11.202 11.202c1.094 0 2.153-.157 3.154-.45v-5.335a6.27 6.27 0 1 1 0-10.839v-5.33c-1-.293-2.057-.45-3.154-.45Zm3.375 6.343v4.304h5.27L24 7.14Zm-.037 5.377v4.304h9.423l-4.156-4.304z"},
    {"retroarch", "M6.84 5.76L8.4 7.68H5.28l-.72 2.88H2.64l.72-2.88H1.44L0 13.44h3.84l-.48 1.92h3.36L4.2 18.24h2.82l2.34-2.88h5.28l2.34 2.88h2.82l-2.52-2.88h3.36l-.48-1.92H24l-1.44-5.76h-1.92l.72 2.88h-1.92l-.72-2.88H15.6l1.56-1.92h-2.04l-1.68 1.92h-2.88L8.88 5.76zm.24 3.84H9v1.92H7.08zm7.925 0h1.92v1.92h-1.92Z"},
    {"wii", "M11.133 8.432c-.465 0-.835.359-.835.814.007.454.381.817.835.812.488 0 .873-.358.873-.81 0-.455-.385-.816-.873-.816zm2.93 0c-.465 0-.848.359-.848.814 0 .442.383.812.848.812.477 0 .861-.358.861-.81 0-.455-.385-.816-.861-.816zM4.833 8.77c-.465 0-.776.232-.938.756-.152.533-1.116 4.242-1.116 4.242l-1.267-4.94H0s1.451 5.264 1.65 5.881c.15.476.521.86 1.058.86.627 0 .917-.454 1.045-.86.14-.421 1.08-3.895 1.08-3.895s.942 3.476 1.069 3.895c.14.406.431.86 1.047.86.547 0 .906-.385 1.07-.86.196-.617 1.65-5.881 1.65-5.881H8.148l-1.258 4.94s-.963-3.709-1.125-4.242c-.15-.526-.479-.756-.93-.756h-.002zm5.605 2.09v4.662h1.441V10.86h-1.441zm2.916 0v4.662h1.442V10.86h-1.442z", false, -0.238f, 4.277f, 15.4f},
    {"wiiu", "M17.718 8.443c-.53 0-.99.335-.99.858v3.315c0 .809.56 1.289 1.377 1.289h4.647c.689 0 1.248-.477 1.248-1.162V9.345c0-.412-.308-.86-.688-.86h-1.075v2.799c0 2.122-3.701 2.104-3.701.04v-2.88h-.818zm1.679 0v2.453c0 1.636 1.934 1.402 1.934.256V8.445h-1.934v-.002z", false, 16.464f, 7.274f, 7.8f},
    {"gamecube", "m 274.90625,281.03128 0,128.75 0.0312,0.0312 111.5,64.375 0,-44.28125 -39.0625,-22.5625 -34.09375,-19.6875 0,-39.375 0,-0.0312 -0.0312,-45.0625 -38.3437,-22.1562 z m 58.46875,34.03125 0,61.25 53.0625,30.65625 0,-61.28125 z M 386.40625,216.65625 l -111.5,64.375 38.34375,22.15625 39.0625,-22.5625 34.125,-19.6875 34.09375,19.6875 0.0312,0.0312 14.125,8.125 38.3125,-22.125 -86.5625,-50 -0.0312,0 z m 0,67.84375 -53.03125,30.625 53.0625,30.625 0,-0.0625 52.875,-30.65625 L 386.40625,284.5 z m -53.03125,91.875 0,0.0312 53.03125,30.625 L 333.375,376.375 z M 497.9375,281.03125 l -111.5,64.65625 0,0.5625 0,60.71875 53.0625,-30.65625 0,-16.4375 20.09375,-11.59375 0,39.375 -73.15625,42.25 0,44.28125 111.5,-64.375 z", false, 255.42f, 214.42f, 262.0f},
    // Drawn here: the four panes and the two Joy-Con.
    // DRM-free games: an open padlock.
    {"drmfree", "M6.5 9.5V7A5.5 5.5 0 0 1 17.1 4.9L14.8 5.9A3 3 0 0 0 9 7V9.5H18.5A2 2 0 0 1 20.5 11.5V21A2 2 0 0 1 18.5 23H5.5A2 2 0 0 1 3.5 21V11.5A2 2 0 0 1 5.5 9.5ZM12 13.4A1.9 1.9 0 0 0 11 16.9V19.4H13V16.9A1.9 1.9 0 0 0 12 13.4Z", true},
    // Aplikacje: a window of tiles.
    {"apps", "M4.5 2.5H19.5A3 3 0 0 1 22.5 5.5V18.5A3 3 0 0 1 19.5 21.5H4.5A3 3 0 0 1 1.5 18.5V5.5A3 3 0 0 1 4.5 2.5ZM4.5 4.5A1 1 0 0 0 3.5 5.5V18.5A1 1 0 0 0 4.5 19.5H19.5A1 1 0 0 0 20.5 18.5V5.5A1 1 0 0 0 19.5 4.5Z"
             "M6.5 7H11V11H6.5ZM13 7H17.5V11H13ZM6.5 13H11V17H6.5ZM13 13H17.5V17H13Z", true},
    {"windows", "M1 1h10.4v10.4H1zM12.6 1H23v10.4H12.6zM1 12.6h10.4V23H1zM12.6 12.6H23V23H12.6z"},
    // Xbox: the sphere logo (four shapes, non-zero), in its own 90-unit box.
    {"xbox", "M 41.257 10.983 c -3.77 -1.913 -9.585 -3.967 -12.796 -4.522 c -1.125 -0.193 -3.045 -0.303 -4.265 -0.24 c -2.651 0.134 -2.533 -0.004 1.718 -2.012 c 3.534 -1.67 6.482 -2.651 10.486 -3.492 C 40.9 -0.23 49.363 -0.24 53.792 0.693 c 4.783 1.009 10.417 3.105 13.591 5.06 l 0.945 0.579 l -2.164 -0.109 c -4.303 -0.217 -10.574 1.521 -17.306 4.795 c -2.03 0.989 -3.795 1.777 -3.925 1.756 c -0.129 -0.025 -1.784 -0.831 -3.68 -1.793 H 41.257 z M 81.19 70.83 c 0.415 -2.024 -0.11 -5.74 -1.338 -9.489 c -2.661 -8.118 -11.556 -23.219 -19.725 -33.488 l -2.572 -3.233 l 2.783 -2.554 c 3.632 -3.335 6.154 -5.332 8.876 -7.029 c 2.146 -1.338 5.215 -2.523 6.534 -2.523 c 0.812 0 3.676 2.98 5.986 6.22 c 3.58 5.018 6.212 11.113 7.546 17.449 c 0.862 4.098 0.935 12.859 0.139 16.947 c -0.659 3.354 -2.039 7.701 -3.377 10.65 c -1.014 2.209 -3.513 6.501 -4.61 7.897 c -0.565 0.718 -0.565 0.717 -0.251 -0.832 L 81.19 70.83 z M 40.515 89.815 c -6.929 -0.664 -13.944 -3.152 -19.97 -7.084 c -5.05 -3.293 -6.189 -4.649 -6.189 -7.352 c 0 -5.429 5.97 -14.94 16.184 -25.779 c 5.799 -6.158 13.878 -13.371 14.751 -13.177 c 1.7 0.379 15.28 13.626 20.365 19.864 c 8.04 9.859 11.734 17.934 9.857 21.533 c -1.427 2.736 -10.284 8.084 -16.79 10.139 C 53.359 89.653 46.316 90.37 40.515 89.815 z M 7.535 69.735 C 3.339 63.297 1.219 56.96 0.196 47.793 c -0.339 -3.027 -0.22 -4.757 0.766 -10.971 c 1.226 -7.736 5.635 -16.696 10.935 -22.205 c 2.256 -2.342 2.457 -2.405 5.208 -1.474 c 3.335 1.129 6.9 3.592 12.43 8.594 l 3.23 2.921 L 31 26.821 c -8.184 10.047 -16.821 24.296 -20.073 33.109 C 9.161 64.719 8.45 69.528 9.213 71.53 c 0.512 1.353 0.042 0.849 -1.683 -1.792 L 7.535 69.735 z", false, 0.0f, 0.0f, 90.0f},
    // Amazon Games: its own "games" wordmark with the smile (the logo the owner supplied), framed as a square around
    // its full width, even-odd like the original.
    {"amazon", "M50.38,59.78c1.09-3.68,1-8.31,1-13.08V12.56c0-1.64.4-6.32-.25-7.29s-3.15-.75-4.9-.75c-5,0-7.22-.69-7.67,4.08l-.19.13c-3.92-3-7.65-5.85-14.84-5.72l-2.39.19a22.76,22.76,0,0,0-4.08,1A19.69,19.69,0,0,0,6.31,15a36.62,36.62,0,0,0-2.08,7.36,23.87,23.87,0,0,0-.38,7.54c.38,2.36.15,4.42.63,6.48,1.74,7.39,5.21,13.15,11.57,15.9a20.21,20.21,0,0,0,11.13,1.39A21,21,0,0,0,34.35,51l2.7-2h.06A22.54,22.54,0,0,1,37,55.75c-1.12,6.39-3,8.54-9.37,9.68a18,18,0,0,1-5.41.13l-5.28-.69L9.2,63a1.69,1.69,0,0,0-1.26,1.07,40.2,40.2,0,0,0,.25,7.8c.89,1.48,3.75,2.07,5.54,2.64,6,1.91,15.69,2.83,22.19.57C43.36,72.52,48.07,67.51,50.38,59.78ZM37.17,22.87V40.41a15.23,15.23,0,0,1-4.33,2.14c-10.59,3.32-14.59-4.12-14.59-13.89a25.33,25.33,0,0,1,1.13-8.87c.93-2.4,2.37-4.5,4.72-5.47.84-.34,1.85-.26,2.76-.63a21.18,21.18,0,0,1,7.8,1.2L37,16C37.57,17,37.17,21.31,37.17,22.87ZM79.74,56.32a25.65,25.65,0,0,0,8.36-3.21l3.33-2.45c.86,1.11.52,2.8,1.63,3.65s9.68,1.16,10.5,0,.44-3.67.44-5.41V26.46c0-4.37.33-9.26-.69-12.7C100.92,5.67,94.08,2.89,83.51,3l-5.66.37a62,62,0,0,0-9.56,2.08c-1.36.47-3.44.82-4,2.07s-.45,7.84.31,8.36c1.12.77,6.5-1,8-1.32,4.34-.94,14.24-1.9,16.66,1.2C91,18,90.71,22.37,90.67,26.39c-1,.24-2.72-.42-3.77-.63l-4.78-.5a18,18,0,0,0-5.28.19c-8.2,1.41-14,4.53-15.9,12.13C58,49.27,68.13,58.77,79.74,56.32ZM77.35,34.63c1.19-.7,2.67-.51,4.15-1.07,3.35,0,6.18.51,9,.63.51,1.12.14,6.83.12,8.55-2.39,3.17-12,6.33-15.27,1.82C73,41.23,74.57,36.26,77.35,34.63Zm38.53,16c0,1.75-.21,3.48.88,4.15.62.37,2.09.19,3,.19,2.09,0,9.28.44,10.06-.57,1-1.25.44-7.82.44-10.12V16.84a19.35,19.35,0,0,1,6.1-2.27c3.38-.79,7.86-.8,9.55,1.45,1.49,2,1.26,5.56,1.26,9.05v19c0,2.58-.58,9.79.88,10.69.9.54,5,.19,6.41.19s5.54.34,6.42-.32c1.18-.89.69-7.28.69-9.56q0-14.13.06-28.29c.48-.79,2.45-1.11,3.4-1.44,4.14-1.46,10.62-2.42,12.63,1.63,1,2.1.69,5.92.69,9V44.81c0,2.24-.5,8.33.44,9.56.55.71,1.83.57,3.08.57,1.88,0,9.33.33,10.19-.32,1.24-.94.75-4.74.75-6.85V28.22c0-8.24.64-15.75-3-20.44-6.52-8.5-23.71-3.95-30,1.45h-.25C157.15,5.18,153,2.9,146.44,3l-2.64.19a30.21,30.21,0,0,0-5.28,1.19,40.58,40.58,0,0,0-6.35,3l-3.08,1.89c-1.12-1.35-.44-3.54-2-4.46-.61-.37-8.67-.47-9.8-.19a2,2,0,0,0-1.07.69c-.66,1-.32,7.59-.32,9.49Zm96.32,2.13c6.17,3.87,17.31,4.71,26.09,2.52,2.21-.55,6.52-1.33,7.29-3.14a48.27,48.27,0,0,0,.12-7.55,1.83,1.83,0,0,0-.81-.94c-.79-.34-2,.24-2.77.44l-6.48,1.19a23.66,23.66,0,0,1-7.16.26,39.37,39.37,0,0,1-5-.7c-4.92-1.49-8.19-5.16-8.24-11.44,1.17-.53,5-.12,6.6-.12h16c2.3,0,6,.47,7.41-.57,1.89-1.41,1.75-10.85,1.14-13.89-2.07-10.3-8.28-16-20.75-15.78l-1.51.06-4.53.63c-4.86,1.22-9.05,3.46-11.75,6.85a25.69,25.69,0,0,0-3.71,6C201.68,22.42,201,33,203.08,40,204.76,45.59,207.71,49.93,212.2,52.73Zm3.7-32.56c1.13-3.25,3-5.62,6.29-6.66L225,13c7.46-.07,9.52,3.79,9.43,11.26-1,.46-4.25.12-5.66.12H215.21C214.8,23.33,215.58,21.1,215.9,20.17Zm77.65,13.2c-3-5.2-9.52-7.23-15.34-9.62-2.76-1.13-7.28-2.08-7.93-5.28-1.37-6.84,12.69-4.86,16.85-3.83,1.16.28,3.85,1.33,4.59.37s.38-3.29.38-4.77c0-1.23.16-2.8-.32-3.59-.72-1.21-2.61-1.55-4.08-2A36.6,36.6,0,0,0,276,3l-3.59.25A29.08,29.08,0,0,0,265.88,5a14.84,14.84,0,0,0-8,7.79c-2.23,5.52-.14,12.84,3.21,15.53,4,3.23,9.43,5.07,14.58,7.17,2.6,1.06,5.55,1.67,6.1,4.78,1.49,8.45-14.51,5.39-19.3,4.15-1-.27-4.16-1.34-5-.88-1.14.65-.69,3.85-.69,5.59,0,1-.15,2.42.25,3.08,1.2,2,7.83,3.26,10.75,3.84,11.6,2.3,21.92-1.62,25.65-8.93C295.3,43.59,295.64,37,293.55,33.37ZM252.81,83l-2.2.13a37.54,37.54,0,0,0-6.35.69,43.91,43.91,0,0,0-13.52,4.72c-1,.61-5,2.58-4.27,4.4.57,1.46,6.36.25,8.23.12,3.7-.25,5.51-.57,9-.56h6.41a35.9,35.9,0,0,1,5.73.37,8.52,8.52,0,0,1,3.45,1.64c1.46,1.25,1.19,5.49.69,7.48a139.33,139.33,0,0,1-5.78,18.86c-.41,1-3.64,7.3-.06,6.54,1.62-.35,4.9-4,5.91-5.22,5-6.39,8.15-13.75,10.5-23,.54-2.15,1.78-10.6.56-12.57C269.11,83.34,258.52,82.89,252.81,83ZM245,101l-5.72,2.51-9.49,3.58c-8.44,3.27-17.84,5.41-27.23,7.74l-11,2.07-12.95,1.7-4.15.31c-1.66.35-3.61.15-5.47.44a83.4,83.4,0,0,1-12.38.51l-9.37.06-6.73-.25-4.33-.25c-1-.2-2.18-.06-3.27-.26l-13.14-1.44c-3.89-.73-8.07-1-11.76-2l-3.08-.51L93.5,112.65c-8.16-2.55-16.27-4.54-23.89-7.48-8.46-3.27-17.29-6.84-24.77-11.26l-7.41-4.27c-1.35-.81-2.44-2-4.59-2-1.6.79-2.09,1.83-1,3.71a12.73,12.73,0,0,0,2.89,2.83l3.4,3.14c4.9,3.9,9.82,7.91,15.15,11.38,4.6,3,9.5,5.55,14.33,8.36l7.23,3.46c4.13,1.82,8.42,3.7,12.76,5.4l11.13,3.71c6,2,12.53,3,19,4.59l13.64,2,4.4.32,7.42.56h2.7a30.39,30.39,0,0,0,7.92.07l2.83-.07,3.46-.06,11.82-.94c5.3-1.18,10.88-1,15.9-2.52l11.57-2.82a195.36,195.36,0,0,0,20.31-7.11,144.13,144.13,0,0,0,23.63-12.57c2.56-1.72,6.18-3,6.86-6.6C250.75,101.43,247.63,100.27,245,101Z", true, 3.69f, -75.42f, 291.29f},
    // Simple Icons (CC0): itchdotio.
    {"itch", "M3.13 1.338C2.08 1.96.02 4.328 0 4.95v1.03c0 1.303 1.22 2.45 2.325 2.45 1.33 0 2.436-1.102 2.436-2.41 0 1.308 1.07 2.41 2.4 2.41 1.328 0 2.362-1.102 2.362-2.41 0 1.308 1.137 2.41 2.466 2.41h.024c1.33 0 2.466-1.102 2.466-2.41 0 1.308 1.034 2.41 2.363 2.41 1.33 0 2.4-1.102 2.4-2.41 0 1.308 1.106 2.41 2.435 2.41C22.78 8.43 24 7.282 24 5.98V4.95c-.02-.62-2.082-2.99-3.13-3.612-3.253-.114-5.508-.134-8.87-.133-3.362 0-7.945.053-8.87.133zm6.376 6.477a2.74 2.74 0 0 1-.468.602c-.5.49-1.19.795-1.947.795a2.786 2.786 0 0 1-1.95-.795c-.182-.178-.32-.37-.446-.59-.127.222-.303.412-.486.59a2.788 2.788 0 0 1-1.95.795c-.092 0-.187-.025-.264-.052-.107 1.113-.152 2.175-.168 2.95v.005l-.006 1.167c.02 2.334-.23 7.564 1.03 8.85 1.952.454 5.545.662 9.15.663 3.605 0 7.198-.21 9.15-.664 1.26-1.284 1.01-6.514 1.03-8.848l-.006-1.167v-.004c-.016-.776-.06-1.838-.168-2.951-.077.027-.172.052-.263.052a2.788 2.788 0 0 1-1.95-.795c-.184-.178-.36-.368-.486-.59-.127.22-.265.412-.447.59a2.786 2.786 0 0 1-1.95.794c-.756 0-1.446-.305-1.946-.793a2.74 2.74 0 0 1-.468-.602 2.738 2.738 0 0 1-.463.602 2.787 2.787 0 0 1-1.95.794h-.16a2.787 2.787 0 0 1-1.95-.793 2.738 2.738 0 0 1-.463-.602zm-2.004 2.59c.794 0 1.5.565 1.908 1.213.84-.086 1.714-.13 2.59-.13.876 0 1.75.044 2.59.13.408-.648 1.114-1.214 1.908-1.214 3.009 0 3.774 3.314 3.774 6.278 0 2.094-.724 3.326-2.037 3.326-1.498 0-2.61-1.258-3.04-2.852a27.14 27.14 0 0 1-3.195.172 27.14 27.14 0 0 1-3.195-.172c-.43 1.594-1.542 2.852-3.04 2.852-1.313 0-2.037-1.232-2.037-3.326 0-2.964.765-6.278 3.774-6.278zM12 13.564c-.002.002-2.11 1.954-2.494 2.642l1.503-.06v1.31c0 .118.497.072.99.072.494 0 .991.046.991-.072v-1.31l1.503.06c-.383-.688-2.49-2.64-2.493-2.642z"},
    // A grass block in three faces, the top with its drip edge: Minecraft (MultiMC / Prism).
    {"minecraft", "M12 1.6 22.4 6.8 12 12 1.6 6.8zM1.4 8.6 11.1 13.5V22.4L1.4 17.5zM22.6 8.6V17.5L12.9 22.4V13.5zM1.4 8.6l9.7 4.9v2.6l-2.4-1.2v1.4L6.3 15.1v-1.4L3.8 12.5v1.6L1.4 12.9z", true},
    {"switch", "M10.6 1H6.8A5.3 5.3 0 0 0 1.5 6.3v11.4A5.3 5.3 0 0 0 6.8 23h3.8zM8.6 3v18H6.8a3.3 3.3 0 0 1-3.3-3.3V6.3A3.3 3.3 0 0 1 6.8 3zM6.4 5.6a1.9 1.9 0 1 0 0 3.8a1.9 1.9 0 1 0 0-3.8zM13.4 1h3.8a5.3 5.3 0 0 1 5.3 5.3v11.4a5.3 5.3 0 0 1-5.3 5.3h-3.8zM17.6 12a2.1 2.1 0 1 0 0 4.2a2.1 2.1 0 1 0 0-4.2z", true},
};

// SVG path data → a Direct2D figure list: M L H V C S Q T A Z, absolute and relative, with implicit
// repeats and the compact number and flag forms of minified paths.
class Parser {
public:
    explicit Parser(const char* text) : p_(text) {}
    void skip() { while (*p_ == ' ' || *p_ == ',' || *p_ == '\n' || *p_ == '\t' || *p_ == '\r') ++p_; }
    bool end() { skip(); return !*p_; }
    bool command(char& c) {
        skip();
        if (!std::isalpha(static_cast<unsigned char>(*p_))) return false;
        c = *p_++;
        return true;
    }
    bool number(float& value) {
        skip();
        const char* s = p_;
        double sign = 1;
        if (*s == '+' || *s == '-') { if (*s == '-') sign = -1; ++s; }
        double whole = 0;
        bool digits = false;
        while (std::isdigit(static_cast<unsigned char>(*s))) { whole = whole * 10 + (*s - '0'); ++s; digits = true; }
        if (*s == '.') {
            ++s;
            double scale = 0.1;
            while (std::isdigit(static_cast<unsigned char>(*s))) { whole += (*s - '0') * scale; scale *= 0.1; ++s; digits = true; }
        }
        if (!digits) return false;
        if (*s == 'e' || *s == 'E') {
            const char* e = s + 1;
            int esign = 1, exponent = 0;
            if (*e == '+' || *e == '-') { if (*e == '-') esign = -1; ++e; }
            if (std::isdigit(static_cast<unsigned char>(*e))) {
                while (std::isdigit(static_cast<unsigned char>(*e))) { exponent = exponent * 10 + (*e - '0'); ++e; }
                whole *= std::pow(10.0, esign * exponent);
                s = e;
            }
        }
        value = static_cast<float>(sign * whole);
        p_ = s;
        return true;
    }
    bool flag(bool& value) {
        skip();
        if (*p_ != '0' && *p_ != '1') return false;
        value = *p_++ == '1';
        return true;
    }
    bool startsNumber() {
        skip();
        return std::isdigit(static_cast<unsigned char>(*p_)) || *p_ == '-' || *p_ == '+' || *p_ == '.';
    }

private:
    const char* p_;
};

} // namespace

std::string_view sourceKey(GameSource source) {
    switch (source) {
    case GameSource::steam: return "steam";
    case GameSource::gog: return "gog";
    case GameSource::epic: return "epic";
    case GameSource::battlenet: return "battlenet";
    case GameSource::ea: return "ea";
    case GameSource::ubisoft: return "ubisoft";
    case GameSource::xbox: return "xbox";
    case GameSource::drmfree: return "drmfree";
    case GameSource::multimc: return "minecraft";
    case GameSource::gacha: return "gacha";
    case GameSource::amazon: return "amazon";
    case GameSource::itch: return "itch";
    case GameSource::app: return "apps";
    default: return {};
    }
}

std::string_view consoleKey(std::wstring_view console) {
    if (console.starts_with(L"PS")) return "playstation"; // PS1–PS5, PSP, PS Vita.
    if (console == L"Switch" || console == L"Switch 2") return "switch"; // Switch 2: the same mark.
    if (console == L"Wii") return "wii";   // The Wii U logo's Wii...
    if (console == L"Wii U") return "wiiu"; // ...and its U.
    if (console == L"GameCube" || console == L"Wii / GameCube") return "gamecube";
    if (console.starts_with(L"Xbox")) return "xbox"; // Xbox, Xbox 360, Xbox One, Xbox Series.
    if (console == L"Amiga") return "commodore";
    if (console == L"Retro") return "retroarch";
    if (console == L"PC") return "windows";
    return {};
}

std::string_view gameKey(const Game& game) {
    if (hasDisplayPlatform(game)) return consoleKey(game.display_platform);
    if (!game.platform.empty()) {
        if (const auto mark = consoleKey(game.platform); !mark.empty()) return mark;
    }
    return sourceKey(game.source);
}

const Icon* find(std::string_view key) {
    for (const auto& icon : icons) if (icon.key == key) return &icon;
    return nullptr;
}

namespace {
// launchme's logo (res/launchme_logo.svg, viewBox 0 0 1084 256): the portal symbol, then the eight letters of the wordmark.
constexpr const char* logo_path =
    "M28 228 V128 A100 100 0 0 1 228 128 V228 H172 V128 A44 44 0 0 0 84 128 V172 H128 V228 Z"
    "M288 183.38V58H308.53V183.38Z"
    "M354.43 185.94Q344.4 185.94 337.49 182.15Q330.59 178.37 327.06 172.05Q323.53 165.73 323.53 158.14Q323.53 151.46 325.75 146.16Q327.98 140.86 332.59 136.98"
    "Q337.2 133.09 344.48 130.59Q350.08 128.75 357.51 127.34Q364.94 125.92 373.7 124.68Q382.45 123.44 392.05 122L384.66 126.12Q384.73 116.58 380.4 112.06"
    "Q376.07 107.53 365.72 107.53Q359.52 107.53 353.73 110.45Q347.94 113.37 345.62 120.41L326.83 114.52Q330.25 102.87 339.87 95.79Q349.49 88.71 365.78 88.71"
    "Q378.07 88.71 387.39 92.7Q396.7 96.7 401.26 105.85Q403.73 110.68 404.25 115.76Q404.76 120.83 404.76 126.86V183.38H386.73V163.4L389.72 166.69"
    "Q383.49 176.63 375.17 181.29Q366.84 185.94 354.43 185.94ZM358.5 169.54Q365.49 169.54 370.43 167.06Q375.36 164.58 378.32 161.03Q381.27 157.48 382.27 154.27"
    "Q383.87 150.35 384.12 145.28Q384.37 140.21 384.37 137.04L390.68 138.95Q381.33 140.44 374.67 141.52Q368.01 142.6 363.26 143.57Q358.51 144.55 354.83 145.77"
    "Q351.29 147.08 348.81 148.76Q346.33 150.45 345.01 152.68Q343.69 154.91 343.69 157.88Q343.69 161.25 345.37 163.89Q347.05 166.52 350.35 168.03"
    "Q353.64 169.54 358.5 169.54Z"
    "M455.98 186Q445.79 186 439.13 182.62Q432.47 179.23 428.54 173.92Q424.62 168.61 422.74 162.64Q420.87 156.66 420.31 151.32Q419.76 145.98 419.76 142.7"
    "V91.27H440.57V135.65Q440.57 139.91 441.19 145.21Q441.81 150.5 443.95 155.41Q446.1 160.33 450.41 163.48Q454.71 166.64 462.09 166.64Q465.99 166.64 469.82 165.37"
    "Q473.65 164.09 476.75 161Q479.85 157.91 481.73 152.43Q483.61 146.95 483.61 138.6L495.81 143.84Q495.81 155.56 491.25 165.14Q486.69 174.71 477.83 180.36"
    "Q468.97 186 455.98 186ZM486.12 183.38V154.81H483.61V91.27H504.28V183.38Z"
    "M584.14 183.38V139Q584.14 134.72 583.52 129.43Q582.91 124.15 580.76 119.23Q578.61 114.32 574.3 111.17Q570 108.01 562.62 108.01Q558.72 108.01 554.89 109.28"
    "Q551.06 110.56 547.96 113.65Q544.86 116.74 542.98 122.18Q541.1 127.63 541.1 136.05L528.9 130.81Q528.9 119.09 533.46 109.51Q538.03 99.94 546.88 94.29"
    "Q555.74 88.65 568.73 88.65Q578.92 88.65 585.58 92.03Q592.25 95.42 596.17 100.73Q600.09 106.04 601.97 112.01Q603.85 117.99 604.4 123.33Q604.95 128.67 604.95 131.95"
    "V183.38ZM520.28 183.38V91.27H538.59V119.84H541.1V183.38Z"
    "M663.08 185.94Q648.85 185.94 638.77 179.59Q628.69 173.23 623.34 162.24Q618 151.24 617.95 137.32Q618 123.21 623.53 112.22Q629.06 101.23 639.21 94.97"
    "Q649.36 88.71 663.36 88.71Q679.07 88.71 689.94 96.58Q700.82 104.46 704.07 118.1L683.6 123.71Q681.26 116.26 675.7 112.11Q670.14 107.95 663.08 107.95"
    "Q655.03 107.95 649.85 111.78Q644.68 115.6 642.21 122.24Q639.73 128.88 639.7 137.32Q639.75 150.47 645.63 158.58Q651.5 166.7 663.08 166.7Q671.31 166.7 676.03 162.93"
    "Q680.75 159.16 683.15 152.11L704.07 156.74Q699.85 170.82 689.19 178.38Q678.53 185.94 663.08 185.94Z"
    "M781.93 183.38V139Q781.93 134.72 781.31 129.43Q780.7 124.15 778.55 119.23Q776.4 114.32 772.09 111.17Q767.79 108.01 760.41 108.01Q756.51 108.01 752.68 109.28"
    "Q748.85 110.56 745.75 113.65Q742.65 116.74 740.77 122.18Q738.89 127.63 738.89 136.05L726.69 130.81Q726.69 119.09 731.25 109.51Q735.82 99.94 744.67 94.29"
    "Q753.53 88.65 766.52 88.65Q776.71 88.65 783.37 92.03Q790.03 95.42 793.96 100.73Q797.88 106.04 799.76 112.01Q801.63 117.99 802.19 123.33Q802.74 128.67 802.74 131.95"
    "V183.38ZM718.07 183.38V60.56H736.38V125.24H738.89V183.38Z"
    "M929.51 183.38 929.54 127.46Q929.54 117.93 924.83 112.6Q920.12 107.27 912.14 107.27Q907.18 107.27 903.26 109.57Q899.35 111.86 897.04 116.22Q894.74 120.58 894.74 126.69"
    "L885.59 121.29Q885.52 111.71 889.91 104.41Q894.3 97.12 901.79 93.06Q909.27 88.99 918.48 88.99Q933.81 88.99 941.94 98.14Q950.07 107.29 950.07 122.26L950.04 183.38Z"
    "M818.74 183.38V91.27H836.91V119.84H839.41V183.38ZM874.21 183.38 874.24 127.66Q874.24 118.06 869.55 112.67Q864.86 107.27 856.79 107.27Q848.95 107.27 844.18 112.65"
    "Q839.41 118.03 839.41 126.69L830.26 120.55Q830.26 111.54 834.69 104.41Q839.13 97.28 846.66 93.13Q854.2 88.99 863.61 88.99Q873.93 88.99 880.86 93.38"
    "Q887.79 97.76 891.27 105.31Q894.74 112.86 894.74 122.34L894.71 183.38Z"
    "M1010.04 185.94Q996.06 185.94 985.5 179.88Q974.94 173.82 969.01 163.08Q963.07 152.34 963.07 138.32Q963.07 123.22 968.89 112.09Q974.71 100.96 985.03 94.83"
    "Q995.34 88.71 1008.9 88.71Q1023.19 88.71 1033.21 95.39Q1043.23 102.07 1048.12 114.27Q1053 126.46 1051.79 143.07H1031.39V135.56Q1031.31 120.52 1026.1 113.6"
    "Q1020.9 106.67 1009.75 106.67Q997.15 106.67 990.98 114.49Q984.82 122.31 984.82 137.32Q984.82 151.34 990.98 159.02Q997.15 166.7 1008.9 166.7Q1016.49 166.7 1021.98 163.31"
    "Q1027.47 159.93 1030.45 153.56L1050.78 159.67Q1045.51 172.15 1034.44 179.05Q1023.37 185.94 1010.04 185.94ZM978.34 143.07V127.52H1041.74V143.07Z";

// Path data → a filled Direct2D path geometry in the path's own units.
HRESULT parse(ID2D1Factory* factory, const char* path, bool even_odd, Microsoft::WRL::ComPtr<ID2D1PathGeometry>& geometry) {
    using Microsoft::WRL::ComPtr;
    ComPtr<ID2D1GeometrySink> sink;
    if (const auto hr = factory->CreatePathGeometry(geometry.GetAddressOf()); FAILED(hr)) return hr;
    if (const auto hr = geometry->Open(sink.GetAddressOf()); FAILED(hr)) return hr;
    sink->SetFillMode(even_odd ? D2D1_FILL_MODE_ALTERNATE : D2D1_FILL_MODE_WINDING);
    Parser parser(path);
    D2D1_POINT_2F current{0, 0}, start{0, 0}, control{0, 0};
    char command = 0, previous = 0;
    bool open = false, valid = true;
    const auto begin = [&] { if (!open) { sink->BeginFigure(current, D2D1_FIGURE_BEGIN_FILLED); start = current; open = true; } };
    while (valid && !parser.end()) {
        if (char c; parser.command(c)) command = c;
        else if (!command || !parser.startsNumber()) { valid = false; break; }
        const bool relative = std::islower(static_cast<unsigned char>(command)) != 0;
        const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(command)));
        const auto point = [&](float x, float y) { return relative ? D2D1::Point2F(current.x + x, current.y + y) : D2D1::Point2F(x, y); };
        float a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
        switch (upper) {
        case 'M':
            if (!parser.number(a) || !parser.number(b)) { valid = false; break; }
            if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
            open = false;
            current = point(a, b);
            begin();
            command = relative ? 'l' : 'L'; // Further pairs are lines.
            break;
        case 'L':
            if (!parser.number(a) || !parser.number(b)) { valid = false; break; }
            begin(); current = point(a, b); sink->AddLine(current);
            break;
        case 'H':
            if (!parser.number(a)) { valid = false; break; }
            begin(); current.x = relative ? current.x + a : a; sink->AddLine(current);
            break;
        case 'V':
            if (!parser.number(a)) { valid = false; break; }
            begin(); current.y = relative ? current.y + a : a; sink->AddLine(current);
            break;
        case 'C': {
            if (!parser.number(a) || !parser.number(b) || !parser.number(c) || !parser.number(d) || !parser.number(e) || !parser.number(f)) { valid = false; break; }
            begin();
            const auto p1 = point(a, b), p2 = point(c, d), p3 = point(e, f);
            sink->AddBezier(D2D1::BezierSegment(p1, p2, p3));
            control = p2; current = p3;
            break;
        }
        case 'S': {
            if (!parser.number(c) || !parser.number(d) || !parser.number(e) || !parser.number(f)) { valid = false; break; }
            begin();
            const char last = static_cast<char>(std::toupper(static_cast<unsigned char>(previous)));
            const auto p1 = last == 'C' || last == 'S' ? D2D1::Point2F(2 * current.x - control.x, 2 * current.y - control.y) : current;
            const auto p2 = point(c, d), p3 = point(e, f);
            sink->AddBezier(D2D1::BezierSegment(p1, p2, p3));
            control = p2; current = p3;
            break;
        }
        case 'Q': {
            if (!parser.number(a) || !parser.number(b) || !parser.number(c) || !parser.number(d)) { valid = false; break; }
            begin();
            const auto p1 = point(a, b), p2 = point(c, d);
            sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(p1, p2));
            control = p1; current = p2;
            break;
        }
        case 'T': {
            if (!parser.number(c) || !parser.number(d)) { valid = false; break; }
            begin();
            const char last = static_cast<char>(std::toupper(static_cast<unsigned char>(previous)));
            const auto p1 = last == 'Q' || last == 'T' ? D2D1::Point2F(2 * current.x - control.x, 2 * current.y - control.y) : current;
            const auto p2 = point(c, d);
            sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(p1, p2));
            control = p1; current = p2;
            break;
        }
        case 'A': {
            bool large = false, sweep = false;
            if (!parser.number(a) || !parser.number(b) || !parser.number(c) || !parser.flag(large) || !parser.flag(sweep) ||
                !parser.number(e) || !parser.number(f)) { valid = false; break; }
            begin();
            const auto target = point(e, f);
            if (a == 0 || b == 0) sink->AddLine(target); // A zero radius is a straight line in SVG.
            else sink->AddArc(D2D1::ArcSegment(target, D2D1::SizeF(std::abs(a), std::abs(b)), c,
                                               sweep ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE,
                                               large ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
            current = target;
            break;
        }
        case 'Z':
            if (open) sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            open = false;
            current = start;
            break;
        default: valid = false; break;
        }
        previous = upper == 'M' ? 'M' : command;
        if (upper == 'Z') command = 0; // A number after Z is not a repeat.
    }
    if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
    const auto closed = sink->Close();
    if (!valid) return E_INVALIDARG;
    return closed;
}
} // namespace

HRESULT build(ID2D1Factory* factory, const Icon& icon, ID2D1Geometry** result) {
    using Microsoft::WRL::ComPtr;
    if (!factory || !result) return E_POINTER;
    *result = nullptr;
    ComPtr<ID2D1PathGeometry> geometry;
    if (const auto hr = parse(factory, icon.path, icon.even_odd, geometry); FAILED(hr)) return hr;
    if (icon.left == 0 && icon.top == 0 && icon.size == 24) { *result = geometry.Detach(); return S_OK; }
    // Its own box scaled to the whole 24×24 square.
    ComPtr<ID2D1TransformedGeometry> framed;
    const float scale = 24.0f / icon.size;
    if (const auto hr = factory->CreateTransformedGeometry(geometry.Get(), D2D1::Matrix3x2F::Translation(-icon.left, -icon.top) * D2D1::Matrix3x2F::Scale(scale, scale),
                                                           framed.GetAddressOf()); FAILED(hr)) return hr;
    *result = framed.Detach();
    return S_OK;
}

HRESULT buildLogo(ID2D1Factory* factory, ID2D1Geometry** result) {
    using Microsoft::WRL::ComPtr;
    if (!factory || !result) return E_POINTER;
    *result = nullptr;
    ComPtr<ID2D1PathGeometry> geometry;
    if (const auto hr = parse(factory, logo_path, false, geometry); FAILED(hr)) return hr; // Non-zero, as the SVG.
    *result = geometry.Detach();
    return S_OK;
}

HRESULT buildLogoMark(ID2D1Factory* factory, ID2D1Geometry** result) {
    using Microsoft::WRL::ComPtr;
    if (!factory || !result) return E_POINTER;
    *result = nullptr;
    // The first sub-path of logo_path: the portal.
    constexpr const char* mark = "M28 228 V128 A100 100 0 0 1 228 128 V228 H172 V128 A44 44 0 0 0 84 128 V172 H128 V228 Z";
    ComPtr<ID2D1PathGeometry> geometry;
    if (const auto hr = parse(factory, mark, false, geometry); FAILED(hr)) return hr;
    *result = geometry.Detach();
    return S_OK;
}

} // namespace brand_icons
