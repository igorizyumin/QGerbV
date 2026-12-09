/*------------------------------------------------------------------------------
	Filename: example2.cpp
	
	Description: Loads example2-input.gbx, duplicates it and offsets it to the
		right by the width of the layer, merges the two images, and exports
		the merged image back to another RS274X file. Note: this example
		code uses the gerbv_image_t interface as opposed to the
		gerb_project_t interface.

	Instructions: Make sure you are in the example-code directory, and compile
		this program with the following command:

	c++ -Wall -g `pkg-config --cflags libgerbv` `pkg-config --libs libgerbv` example2.cpp -o example2

	Run with the following command:
	
	./example2

	Common compiling problems:
		1. If you are compiling gerbv from source, make sure you run
			"make install" before trying to compile this example. This
			ensures libgerbv is correctly installed and can be found.
		2. If you installed gerbv to "/usr/local" (the default), many
			distributions don't correctly point pkgconfig to this target.
			To fix this, add the following to your ~/.bashrc file:
			
			export PKG_CONFIG_PATH=/usr/local/lib/pkgconfig/:/usr/lib/pkgconfig/ 

	Note: libgerbv is a C++-only library (C++23); its public header uses
		std::string, std::unique_ptr and other C++ constructs, so this
		example has to be compiled with a C++ compiler.
------------------------------------------------------------------------------*/

#include "gerbv.h"

#include <print>

int
main() {
	/* parse and create the first image (by default, the image will not be
	   offset and will be in its true position */
	std::unique_ptr<gerbv_image_t> originalImage =
		gerbv_create_rs274x_image_from_filename("example2-input.gbx");
	
	/* make sure we parsed the file */
	if (originalImage == nullptr) {
		std::println(stderr, "There was an error parsing the file.");
		return 1;
	}
	
	/* duplicate the image and place it into a new gerbv_image_t */
	const gerbv_user_transformation_t identityTransform = {0, 0, 1, 1, 0, false, false, false};
	std::unique_ptr<gerbv_image_t> duplicatedImage = originalImage->duplicate_image(identityTransform);
	
	/* create a transormation for the second image, and offset it the width
	   of the first image in the x direction */
	gerbv_user_transformation_t newTransformation = {};
	newTransformation.translateX = originalImage->info.max_x -
				originalImage->info.min_x;

	/* merge the duplicated image onto the original image, but use the new
	   offset to move the new copy to the right */
	duplicatedImage->copy_image(newTransformation, *originalImage);
	
	/* export the merged image to a new rs274x file */
	gerbv_export_rs274x_file_from_image("example2-output.gbx", *originalImage, identityTransform);

	return 0;
}