//Copyright (C) 2026 Electronic Arts, Inc.  All rights reserved.
#pragma once
#include <opencv2/core.hpp>
#include <variant>
#include <algorithm>
#include <mutex>
/// <summary>
///A variety of static methods to extend our math functionality over matrixes and vectors 
/// </summary>
namespace iris {
   template <class T> //cant have one method for each of the data types theres way to many 
    class MathUtils
    {
       

    public:

        /// <summary>
        /// Gets the first element of p Partitions in an ordered version of the matrix plus the maximum value.
       /// </summary>
       /// <param name ="mat">The matrix , it is NOT modified</param>
       /// <param name ="p">The number of partitions</param>
       /// <returns> returns an array containing p + 1 values equivalent to the first element of each partition p in an order set plus the largest element.</returns>
        static std::vector<T> getPartitionsFirstElementsandMax(const cv::Mat& mat, int p) {
            std::vector<T> partitionsFirsts(p + 1, 0);//p groups + biggest value, default to 0
            auto mymat = mat.clone();
            cv::Mat flatMat = mymat.reshape(1, mymat.total());
            int partitionSize = std::floor(mymat.total() / p);

            if (mymat.total() == 0 || p <= 0) {
                return partitionsFirsts;
            }

            if (partitionSize == 0) {
                // Not enough elements to form partitions; matches the original
                // behaviour of returning all-zero partition boundaries.
                return partitionsFirsts;
            }

            // The requested order statistics live at strictly non-decreasing
            // indices (0, partitionSize, 2*partitionSize, ...). std::nth_element
            // leaves everything left of the pivot <= it, so each successive
            // selection only needs to search the still-unordered right side.
            // This turns p+1 full O(N) passes into a single amortized O(N)
            // sweep while producing byte-for-byte identical results.
            auto begin = flatMat.begin<T>();
            auto end = flatMat.end<T>();
            auto left = begin;
            for (int i = 0; i < p; i++)
            {
                auto nth = begin + static_cast<size_t>(partitionSize) * i;
                std::nth_element(left, nth, end);
                partitionsFirsts[i] = nth[0];
                left = nth;
            }
            auto maxNth = begin + (static_cast<size_t>(partitionSize) * p - 1);
            std::nth_element(left, maxNth, end);
            partitionsFirsts[p] = maxNth[0];
            return partitionsFirsts;
        }




        /// <summary>
        /// Gets the first element of p Partitions in an ordered version of the vector plus the maximum value.
        /// </summary>
       /// <param name = "vec">The vector , it is NOT modified</param>
       /// <param name ="p">The number of partitions</param>
       /// <returns> an array containing p + 1 values equivalent to the first element of each partition p in an ordered set plus the largest element.</returns>
        static std::vector<T> getPartitionsFirstElementsandMax(const std::vector<T>vec, int p)
        {
            std::vector<T> partitionsFirsts(p + 1, 0);//p groups + biggest value, default to 0
            if (vec.empty() || p <= 0)
            {
                return partitionsFirsts;
            }
            auto myvec = vec;
            int partitionSize = std::floor(myvec.size() / p);

            if (partitionSize == 0) {
                // Not enough elements to form partitions; matches the original
                // behaviour of returning all-zero partition boundaries.
                return partitionsFirsts;
            }

            // See the cv::Mat overload: successive order statistics at
            // non-decreasing indices are found with a single amortized O(N)
            // sweep by only searching the unordered right side each step.
            auto begin = myvec.begin();
            auto end = myvec.end();
            auto left = begin;
            for (int i = 0; i < p; i++)
            {
                auto nth = begin + static_cast<size_t>(partitionSize) * i;
                std::nth_element(left, nth, end);
                partitionsFirsts[i] = *nth;
                left = nth;
            }
            auto maxNth = begin + (static_cast<size_t>(partitionSize) * p - 1);
            std::nth_element(left, maxNth, end);
            partitionsFirsts[p] = *maxNth;
            return partitionsFirsts;


        }

        /// <summary>
        /// Gets the median value of flattened Matrix 
        ///</summary>
        /// <returns> median value of the matrix </returns>
        static float getMedian(const cv::Mat mat)
        {
            auto mymat = mat.clone();
            cv::Mat flatMat = mymat.reshape(1, mymat.total());
            int midElementIndx = flatMat.size().height / 2;
            
            auto nth = flatMat.begin<T>() + midElementIndx;
          
            std::nth_element(flatMat.begin<T>(), nth, flatMat.end<T>());
            
            return nth[0];
        }

        /// <summary>
        ///Gets the median value of a vector 
        /// </summary>
        /// <returns>median value of the vector</returns>
        static float getMedian(std::vector<T> vec)
        {
            
                auto myvec = vec;
                int midElementIndx = myvec.size() / 2;
               
                auto nth = myvec.begin() + midElementIndx;
               
                std::nth_element(myvec.begin(), nth, myvec.end());
                return nth[0];

        }

        ///<summary> 
        ///Applies log to Matrix
        ///</summary>
        static void log(cv::Mat& mat)
        {
            // switch to logarithmic scale
            mat += cv::Scalar::all(1);
            cv::log(mat, mat);
        }

        /// <summary>
        ///Apply log to  Vector 
        /// </summary>
        static void log(std::vector<T>& vec)
        {
            for (int i = 0; i < vec.size(); i++)
            {
                vec[i] = std::log(vec[i]);
            }
        }

        /// <summary> 
        /// get  all values present in the matrix that are not zero
        /// </summary>
        /// <returns> a vector with all the values of the matrix after removing all zeros present </returns>
        static std::vector<T> removeZeros(cv::Mat& mat)
        {
            std::vector<T> nonZeros = std::vector<T>(cv::countNonZero(mat));
            int nelem = 0;
            
           
            for (int i = 0; i < mat.rows; i++)
            {
                auto matRow = mat.row(i);
                for (int j = 0; j < mat.cols; j++)
                {
                    if (matRow.at<T>(j) != 0)
                    {
                        nonZeros[nelem] = matRow.at<T>(j);
                        nelem++;
                    }
                  
                }
            }
            return nonZeros;
        }
        /// <summary> 
         /// get  all values present in the vector that are not zero
         /// </summary>
         /// <returns> a vector with all the values of the vector after removing all zeros present </returns>
        static std::vector<T> removeZeros(std::vector<T>& vec)
        {
            std::vector<T> nonZeros = std::vector<T>(cv::countNonZero(vec));

            //according to docs most efficient is rows by colummn
            int nelem = 0;
        
            for (int i = 0; i < vec.size(); i++)
            {

                if (vec[i] != 0)
                {
                    nonZeros[nelem] = vec[i];
                    nelem++;
                }

            }
            return nonZeros;
        }

        /// <summary> 
        ///Get all elements that fit inside the specified range , minimun and maximun are exclusive.
        /// </summary>
        /// <param name = "mat"> the matrix </param>
        /// <param name = "min"> minumum value for an element to lie outside of the range </param>
        /// <param name = "max"> maximum value  for an element to lie outside of the range  </param>
        /// <returns>an array with all elements in the specified range</returns>
        static std::vector<T > getElementsInRange(cv::Mat& mat, float min, float max)
        {
            std::vector<T> valuesInRange = std::vector<T>(mat.cols * mat.rows);
            int nelem = 0;
            std::mutex myMutex;
           
           mat.forEach<T>( 
                [&min, &max, &nelem, &valuesInRange,&myMutex](T& value, const int* pos)->void {

                    if (value > min && value < max)
                    {
                        myMutex.lock();
                        valuesInRange[nelem] = value ;
                        nelem++;
                        myMutex.unlock();
                        
                    }
                }

            );
            valuesInRange.resize(nelem);
            return valuesInRange;
        }

        /// <summary> 
        ///Get all elements that fit inside the specified range , minimun and maximun are exclusive.
        /// </summary>
        /// <param name = "vec"> the vector </param>
        /// <param name = "min"> minumum value for an element to lie outside of the range </param>
        /// <param name = "max"> maximum value  for an element to lie outside of the range  </param>
        /// <returns>an array with all elements in the specidied range</returns>
        static std::vector<T > getElementsInRange(std::vector<T>vec, float min, float max)
        {
            std::vector<T> valuesInRange = std::vector<T>(vec.size());
            int nelem = 0;
            for (int i = 0; i < vec.size(); i++)
            {


                if (vec[i] > min && vec[i] < max)
                {
                    valuesInRange[nelem] = vec[i];
                    nelem++;


                }

            }
            valuesInRange.resize(nelem);
            return valuesInRange;
        }



    };

   
   


   
    
    

  
    
    

    
    

    
   

  
    
   

    
   
   

    
  
   
}